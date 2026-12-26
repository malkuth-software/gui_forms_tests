// Where an exception of the program's own data and tools goes: a bound list's
// through BindingListProvider.data_error (an edit is refused, a read goes on
// unless somebody listens, a bug always goes on), and a model tool's or an
// inspect section's through ModelTools.failed, never into the library. Each
// row of a table is one kind of exception on one operation.
using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.InteropServices;
using GuiForms.Interop;

internal static unsafe class ClientFailures
{
    private sealed class Reading
    {
        public static Exception? on_get;
        public static Exception? on_set;
        private double held;

        public string Name { get; set; } = string.Empty;

        public double Level
        {
            get => on_get == null ? held : throw on_get;
            set => held = on_set == null ? value : throw on_set;
        }
    }

    private enum Listener
    {
        none,
        contains,
        sends_on,
        throws,
    }

    private static int failures;

    private static void expect(bool condition, string row, string message)
    {
        if (!condition)
        {
            Console.WriteLine("FAIL: " + row + ": " + message);
            ++failures;
        }
    }

    private static gf_status write_level(gf_object source, uint* accepted)
    {
        gf_value level = default;
        level.struct_size = (uint)sizeof(gf_value);
        level.kind = Constants.GF_VALUE_KIND_NUMBER;
        level.number = 4.0;
        fixed (byte* name = "Level"u8)
        {
            return Abi.bindings.set_current_field(source, Utf8.view(name, 5), &level, accepted);
        }
    }

    // Sorting by the column reads every row's value.
    private static gf_status sort_by_level(gf_object source)
    {
        gf_binding_sort_key key = default;
        key.struct_size = (uint)sizeof(gf_binding_sort_key);
        key.direction = Constants.GF_BINDING_SORT_DESCENDING;
        fixed (byte* name = "Level"u8)
        {
            key.column = Utf8.view(name, 5);
            return Abi.bindings.set_sort(source, &key, 1u);
        }
    }

    private static Exception? thrown_by(gf_status status)
    {
        try
        {
            Abi.check(status);
        }
        catch (CallbackFailure failure)
        {
            return failure.InnerException;
        }
        catch (GuiFormsException)
        {
            // A refusal of the library's own, not the program's exception.
        }
        return null;
    }

    private static void provider_row(gf_object source, bool edit, Exception exception, Listener listener, bool raised,
                                     bool goes_on)
    {
        string row = (edit ? "edit, " : "read, ") + exception.GetType().Name + ", listener " + listener;
        List<Reading> readings = new List<Reading>
        {
            new Reading { Name = "north", Level = 1.0 },
            new Reading { Name = "south", Level = 2.0 },
        };
        BindingListProvider provider = BindingListProvider.bind(source, readings);
        int heard = 0;
        ApplicationException own = new ApplicationException("the listener's own");
        if (listener != Listener.none)
        {
            provider.data_error += (sender, arguments) =>
            {
                ++heard;
                expect(ReferenceEquals(sender, provider) && ReferenceEquals(arguments.exception, exception), row,
                       "the listener gets the exception as thrown");
                expect(arguments.operation == (edit ? BindingListOperation.write_value : BindingListOperation.read_value) &&
                           arguments.property == "Level" && arguments.row >= 0 && arguments.row < readings.Count,
                       row, "and where it was thrown");
                if (listener == Listener.throws)
                {
                    throw own;
                }
                arguments.throw_exception = listener == Listener.sends_on;
            };
        }
        uint accepted = 7;
        gf_status status;
        Reading.on_get = edit ? null : exception;
        Reading.on_set = edit ? exception : null;
        try
        {
            status = edit ? write_level(source, &accepted) : sort_by_level(source);
        }
        finally
        {
            Reading.on_get = null;
            Reading.on_set = null;
        }
        Exception? thrown = thrown_by(status);
        Exception? expected = !goes_on ? null : listener == Listener.throws ? own : exception;
        expect(ReferenceEquals(thrown, expected), row,
               goes_on ? "the call throws it" : "the call goes on, but threw " + thrown);
        expect(raised ? heard >= 1 : heard == 0, row, "data_error was raised " + heard + " times");
        expect(ReferenceEquals(provider.last_failure, exception), row, "last_failure keeps it");
        expect(!edit || goes_on || accepted == 0u, row, "the edit is refused");
        expect(readings[0].Level == 1.0 && readings[1].Level == 2.0, row, "the item keeps its value");
        expect(CallbackFailure.take_pending().Length == 0, row, "nothing is left over");
        ulong replaced = 0;
        Abi.check(Abi.bindings.set_sort(source, null, 0u));
        Abi.check(Abi.bindings.set_provider(source, null, 0u, null, &replaced));
    }

    /// <summary>A bound list's exceptions; the number of failed checks.</summary>
    internal static int run_provider(gf_object source)
    {
        failures = 0;
        foreach (bool edit in new[] { true, false })
        {
            ArgumentException data = new ArgumentException("out of range for this sensor");
            provider_row(source, edit, data, Listener.none, false, !edit);
            provider_row(source, edit, data, Listener.contains, true, false);
            provider_row(source, edit, data, Listener.sends_on, true, true);
            provider_row(source, edit, data, Listener.throws, true, true);
            foreach (Exception bug in new Exception[] { new NullReferenceException(), new IndexOutOfRangeException() })
            {
                provider_row(source, edit, bug, Listener.none, false, true);
                provider_row(source, edit, bug, Listener.contains, false, true);
            }
        }
        return failures;
    }

    // Calls ModelTools' own entry point as the library would, with a reply
    // token that is not live: no model is connected to this program.
    private static void enter(string registration, string thunk, string name, Delegate handler)
    {
        const BindingFlags hidden = BindingFlags.NonPublic | BindingFlags.Static;
        Type type = typeof(ModelTools).GetNestedType(registration, BindingFlags.NonPublic)!;
        GCHandle context = GCHandle.Alloc(Activator.CreateInstance(type, name, handler));
        IntPtr entry = typeof(ModelTools).GetMethod(thunk, hidden)!.MethodHandle.GetFunctionPointer();
        void* given = (void*)GCHandle.ToIntPtr(context);
        if (thunk == "call_thunk")
        {
            gf_automation_tool_call call = default;
            call.struct_size = (uint)sizeof(gf_automation_tool_call);
            ((delegate* unmanaged[Cdecl]<void*, gf_automation_tool_call*, void>)entry)(given, &call);
        }
        else
        {
            gf_automation_inspect_call call = default;
            call.struct_size = (uint)sizeof(gf_automation_inspect_call);
            ((delegate* unmanaged[Cdecl]<void*, gf_automation_inspect_call*, void>)entry)(given, &call);
        }
        context.Free();
    }

    private static void tool_row(bool section, bool listener_throws)
    {
        string row = (section ? "inspect section" : "model tool") + (listener_throws ? ", listener throws" : "");
        InvalidOperationException thrown = new InvalidOperationException("secret-path");
        int heard = 0;
        EventHandler<ModelToolFailureEventArgs> listener = (_, arguments) =>
        {
            ++heard;
            expect(ReferenceEquals(arguments.exception, thrown) && arguments.name == "probe" &&
                       arguments.inspect_section == section,
                   row, "the listener gets the exception and the name");
            if (listener_throws)
            {
                throw new ApplicationException("the listener's own");
            }
        };
        System.IO.TextWriter error = Console.Error;
        using System.IO.StringWriter written = new System.IO.StringWriter();
        void call()
        {
            if (section)
            {
                enter("SectionRegistration", "inspect_thunk", "probe", new ModelInspectHandler(_ => throw thrown));
            }
            else
            {
                enter("ToolRegistration", "call_thunk", "probe", new ModelToolHandler((_, _) => throw thrown));
            }
        }
        Console.SetError(written);
        try
        {
            ModelTools.failed += listener;
            call();
            ModelTools.failed -= listener;
            expect(heard == 1, row, "failed is raised once");
            expect(written.ToString().Contains("secret-path") == listener_throws, row,
                   "standard error has it only when the listener failed");
            written.GetStringBuilder().Clear();
            call();
            expect(written.ToString().Contains("secret-path"), row, "without a listener it is written to standard error");
        }
        finally
        {
            Console.SetError(error);
        }
        expect(CallbackFailure.take_pending().Length == 0, row, "it ends no call of the program's");
    }

    /// <summary>A model tool's and an inspect section's exceptions; the number of failed checks.</summary>
    internal static int run_tools()
    {
        failures = 0;
        foreach (bool section in new[] { false, true })
        {
            tool_row(section, false);
            tool_row(section, true);
        }
        return failures;
    }
}

// The C# class tables against the built library: for each generated case
// (ClassHookTests.g.cs, from tools/abi_class_tables.py), a managed subclass
// overriding one OnX hook sees the order contract of gf_abi_classes.h: its
// override runs before the subscribers, they run inside base, skipping base
// suppresses them, and the hook called directly runs them through
// classes.base_raiser. A class that overrides nothing gets no entry (the
// source generator's registration).
using System;
using System.Collections.Generic;
using GuiForms.Forms;
using GuiForms.Interop;

namespace GuiForms.Forms.Tests;

/// <summary>Writes a property of a class table's object (properties.set).</summary>
internal static unsafe class PropertyWrites
{
    public static void set(Component target, ReadOnlySpan<byte> property, gf_value value)
    {
        fixed (byte* name = property)
        {
            Abi.check(Abi.properties.set(target.handle.value, Utf8.view(name, property.Length), &value));
        }
    }
}

/// <summary>A subscription that marks 'S' in a log for each event; Dispose disconnects it.</summary>
internal sealed unsafe class SubscriptionScope : IDisposable
{
    private readonly HookLog log;
    private gf_subscription subscription;

    private SubscriptionScope(HookLog log)
    {
        this.log = log;
    }

    public static SubscriptionScope subscribe(Component source, string interaction, HookLog log)
    {
        SubscriptionScope scope = new SubscriptionScope(log);
        gf_callback callback = Callbacks.to_native(scope.mark);
        byte[] name = System.Text.Encoding.UTF8.GetBytes(interaction);
        gf_subscription made = 0;
        gf_status status;
        fixed (byte* bytes = name)
        {
            status = Abi.events.subscribe(source.handle.value, Utf8.view(bytes, name.Length), &callback, &made);
        }
        if (status != Constants.GF_STATUS_OK)
        {
            Callbacks.free_unregistered(callback);
            Abi.check(status);
        }
        scope.subscription = made;
        return scope;
    }

    private void mark(gf_event* @event)
    {
        log.marks.Add('S');
    }

    public void Dispose()
    {
        if (subscription != 0)
        {
            _ = Abi.events.disconnect(subscription);
            subscription = 0;
        }
    }
}

internal static class Program
{
    private static int failures;

    private static void expect(bool condition, string what)
    {
        if (!condition)
        {
            Console.WriteLine("FAIL: " + what);
            ++failures;
        }
    }

    // Control.pointer_location (windows.pointer_location, ABI 1.3): a control
    // in no window is refused; in a window that has seen no pointer event it
    // reads zero and outside.
    private static unsafe void pointer_location_tests()
    {
        using Panel root = new Panel("forms.pointer.root");
        using Button loose = new Button("forms.pointer.loose");
        bool refused = false;
        try
        {
            _ = loose.pointer_location;
        }
        catch (GuiFormsException failure)
        {
            refused = failure.status == Constants.GF_STATUS_INVALID_STATE;
        }
        expect(refused, "pointer_location refuses a control in no window");
        gf_object window = 0;
        Abi.check(Abi.windows.create(root.handle.value, &window));
        PointerLocation read = root.pointer_location;
        expect(read.location.x == 0.0 && read.location.y == 0.0 && read.window_position.x == 0.0 &&
                   read.window_position.y == 0.0 && !read.inside,
               "a window that has seen no pointer event reads zero, outside");
        Abi.check(Abi.objects.release(window));
    }

    // Control's show_focus_ring by name (properties.get, set and reset, the C
    // ABI's own calls): each type's value, a written one, and the type's back.
    private static unsafe bool shows_focus_ring(Component target)
    {
        gf_value read = default;
        read.struct_size = (uint)sizeof(gf_value);
        ulong required = 0;
        ReadOnlySpan<byte> property = "show_focus_ring"u8;
        fixed (byte* name = property)
        {
            Abi.check(Abi.properties.get(target.handle.value, Utf8.view(name, property.Length), &read, null, 0, &required));
        }
        expect(read.kind == Constants.GF_VALUE_KIND_BOOLEAN, "show_focus_ring is a boolean");
        return read.boolean == 1u;
    }

    private static unsafe void show_focus_ring_tests()
    {
        using Button key = new Button("forms.ring.key");
        expect(shows_focus_ring(key), "a button shows the focus ring until it is written");
        foreach (bool written in new[] { false, true })
        {
            gf_value value = default;
            value.struct_size = (uint)sizeof(gf_value);
            value.kind = Constants.GF_VALUE_KIND_BOOLEAN;
            value.boolean = written ? 1u : 0u;
            PropertyWrites.set(key, "show_focus_ring"u8, value);
            expect(shows_focus_ring(key) == written, "show_focus_ring reads what was written");
        }
        gf_value off = default;
        off.struct_size = (uint)sizeof(gf_value);
        off.kind = Constants.GF_VALUE_KIND_BOOLEAN;
        PropertyWrites.set(key, "show_focus_ring"u8, off);
        ReadOnlySpan<byte> property = "show_focus_ring"u8;
        fixed (byte* name = property)
        {
            Abi.check(Abi.properties.reset(key.handle.value, Utf8.view(name, property.Length)));
        }
        expect(shows_focus_ring(key), "a reset gives show_focus_ring its type's value back");
    }

    private static unsafe int Main()
    {
        ClassHookTests.run(expect);
        pointer_location_tests();
        show_focus_ring_tests();
        ulong invoked = 0;
        Abi.check(Abi.dispatch.run_pending(&invoked));
        Console.WriteLine(failures == 0 ? "GuiForms.Forms: all checks passed" : $"GuiForms.Forms: {failures} failed");
        return failures == 0 ? 0 : 1;
    }
}

// A managed callback's exception goes around the library, on every callback
// route C# has: each row makes one route throw, and the call named by the row
// must throw it again, with the same inner exception, exactly once. A row
// also says whether an event loop would have ended for it, so whether
// CallbackFailure.unhandled is offered it first.
//
// Call CallbackFailures.run() from Main before anything that expects no
// unhandled failure (it counts through its own handler), and
// CallbackFailures.run_window() where the test host has a display.
using System;
using GuiForms.Interop;

internal static unsafe class CallbackFailures
{
    private sealed class RouteException : Exception
    {
        public RouteException(string route) : base(route) { }
    }

    private sealed class Row
    {
        public readonly string name;
        public readonly Action<Row> exercise;
        public int offered;

        public Row(string name, Action<Row> exercise)
        {
            this.name = name;
            this.exercise = exercise;
        }

        public void fail(gf_event* @event) => throw new RouteException(name);
    }

    private static int failures;
    private static Row? current;

    private static void expect(bool condition, Row row, string message)
    {
        if (!condition)
        {
            Console.Error.WriteLine("FAIL: " + row.name + ": " + message);
            ++failures;
        }
    }

    // The call must throw the row's exception, and the next check must not.
    private static void expect_failure(Row row, Action call)
    {
        bool caught = false;
        try
        {
            call();
        }
        catch (CallbackFailure failure)
        {
            caught = failure.InnerException is RouteException thrown && thrown.Message == row.name;
        }
        expect(caught, row, "the call throws the exception its callback threw");
        expect(CallbackFailure.take_pending().Length == 0, row, "it is given back once");
    }

    private static void set_flag(ObjectHandle target, ReadOnlySpan<byte> property, bool state)
    {
        gf_value value = default;
        value.struct_size = (uint)sizeof(gf_value);
        value.kind = Constants.GF_VALUE_KIND_BOOLEAN;
        value.boolean = state ? 1u : 0u;
        gf_status status;
        fixed (byte* name = property)
        {
            status = Abi.properties.set(target.value, Utf8.view(name, property.Length), &value);
        }
        Abi.check(status);
    }

    private static gf_subscription subscribe(ObjectHandle source, EventCallback handler, bool property)
    {
        gf_callback callback = Callbacks.to_native(handler);
        gf_subscription subscription = 0;
        gf_status status;
        fixed (byte* interaction = "checked_changed"u8)
        fixed (byte* name = "checked"u8)
        {
            status = property ? Abi.events.subscribe_property(source.value, Utf8.view(name, 7), &callback, &subscription)
                              : Abi.events.subscribe(source.value, Utf8.view(interaction, 15), &callback, &subscription);
        }
        if (!Abi.accepted(status))
        {
            Callbacks.free_unregistered(callback);
        }
        Abi.check(status);
        return subscription;
    }

    private static void post(gf_object target, EventCallback handler)
    {
        gf_callback callback = Callbacks.to_native(handler);
        gf_status status = Abi.dispatch.begin_invoke(target, &callback);
        if (!Abi.accepted(status))
        {
            Callbacks.free_unregistered(callback);
        }
        Abi.check(status);
    }

    private static void event_route(Row row)
    {
        using ObjectHandle check = ObjectHandle.create("check_box"u8, "failure.event"u8);
        gf_subscription subscription = subscribe(check, row.fail, false);
        expect_failure(row, () => set_flag(check, "checked"u8, true));
        Abi.check(Abi.events.disconnect(subscription));
    }

    private static void property_route(Row row)
    {
        using ObjectHandle check = ObjectHandle.create("check_box"u8, "failure.property"u8);
        gf_subscription subscription = subscribe(check, row.fail, true);
        expect_failure(row, () => set_flag(check, "checked"u8, true));
        Abi.check(Abi.events.disconnect(subscription));
    }

    private static void posted_route(Row row)
    {
        using ObjectHandle label = ObjectHandle.create("label"u8, "failure.posted"u8);
        post(label.value, row.fail);
        expect_failure(row, () =>
        {
            ulong invoked = 0;
            Abi.check(Abi.dispatch.run_pending(&invoked));
        });
    }

    // A handler's own library call fails, and the handler lets it on.
    private static void nested_route(Row row)
    {
        using ObjectHandle outer = ObjectHandle.create("check_box"u8, "failure.outer"u8);
        using ObjectHandle inner = ObjectHandle.create("check_box"u8, "failure.inner"u8);
        gf_subscription first = subscribe(inner, row.fail, false);
        gf_subscription second = subscribe(outer, _ => set_flag(inner, "checked"u8, true), false);
        expect_failure(row, () => set_flag(outer, "checked"u8, true));
        Abi.check(Abi.events.disconnect(first));
        Abi.check(Abi.events.disconnect(second));
    }

    // Runs a window whose posted step is given; closes it when asked to.
    private static void run(Row row, string id, EventCallback step)
    {
        using ObjectHandle root = ObjectHandle.create("panel"u8, System.Text.Encoding.UTF8.GetBytes(id));
        gf_callback ready = Callbacks.to_native(@event => post((*@event).sender, step));
        gf_run_options options = default;
        options.struct_size = (uint)sizeof(gf_run_options);
        options.width = 240.0;
        options.height = 160.0;
        options.ready = &ready;
        gf_status status = Abi.windows.run(root.value, &options);
        if (!Abi.accepted(status))
        {
            Callbacks.free_unregistered(ready);
        }
        Abi.check(status);
    }

    private static void run_route(Row row)
    {
        expect_failure(row, () => run(row, "failure.run", row.fail));
        expect(row.offered == 1, row, "unhandled had it once, before the run ended");
    }

    private static void handled_route(Row row)
    {
        // Handled at the first chance: the run goes on to its own end.
        CallbackFailure.unhandled += handle;
        try
        {
            run(row, "failure.handled", @event =>
            {
                Abi.check(Abi.windows.request_close((*@event).sender));
                row.fail(@event);
            });
        }
        finally
        {
            CallbackFailure.unhandled -= handle;
        }
        expect(row.offered == 1, row, "unhandled had it once");
        expect(CallbackFailure.take_pending().Length == 0, row, "a handled failure goes nowhere else");
    }

    private static void handle(object? sender, CallbackFailureEventArgs arguments)
    {
        arguments.handled = true;
    }

    private static void show_modal(Row row, bool caught)
    {
        using ObjectHandle modal = ObjectHandle.create("panel"u8, "failure.modal"u8);
        gf_callback ready = Callbacks.to_native(@event => post((*@event).sender, row.fail));
        gf_owned_window_options options = default;
        options.struct_size = (uint)sizeof(gf_owned_window_options);
        options.width = 200.0;
        options.height = 120.0;
        options.ready = &ready;
        gf_dialog_result_code result = 0;
        gf_status status = Abi.windows.show_modal(modal.value, &options, &result);
        if (!Abi.accepted(status))
        {
            Callbacks.free_unregistered(ready);
        }
        if (caught)
        {
            expect_failure(row, () => Abi.check(status));
            return;
        }
        Abi.check(status);
    }

    private static void modal_caught_route(Row row)
    {
        run(row, "failure.modal.run", @event =>
        {
            show_modal(row, true);
            Abi.check(Abi.windows.request_close((*@event).sender));
        });
        expect(row.offered == 1, row, "unhandled had it once");
    }

    private static void modal_uncaught_route(Row row)
    {
        expect_failure(row, () => run(row, "failure.modal.outer", _ => show_modal(row, false)));
        expect(row.offered == 1, row, "one failure is offered once, though two loops end");
    }

    private static void count_offered(object? sender, CallbackFailureEventArgs arguments)
    {
        if (current != null)
        {
            ++current.offered;
        }
    }

    private static int run_rows(Row[] rows)
    {
        failures = 0;
        UnhandledCallbackPolicy policy = CallbackFailure.unhandled_policy;
        CallbackFailure.unhandled_policy = UnhandledCallbackPolicy.end_run;
        CallbackFailure.unhandled += count_offered;
        try
        {
            foreach (Row row in rows)
            {
                current = row;
                row.exercise(row);
            }
        }
        finally
        {
            current = null;
            CallbackFailure.unhandled -= count_offered;
            CallbackFailure.unhandled_policy = policy;
        }
        return failures;
    }

    /// <summary>The routes that need no window; the number of failed checks.</summary>
    internal static int run()
    {
        Row[] rows =
        {
            new Row("event subscription", event_route),
            new Row("property subscription", property_route),
            new Row("posted callback", posted_route),
            new Row("nested callbacks", nested_route),
        };
        int failed = run_rows(rows);
        foreach (Row row in rows)
        {
            expect(row.offered == 0, row, "a failure an ordinary call returns is not offered to unhandled");
        }
        return Math.Max(failed, failures);
    }

    /// <summary>The routes of a running window; needs a display.</summary>
    internal static int run_window()
    {
        Row[] rows =
        {
            new Row("run", run_route),
            new Row("run, handled at the first chance", handled_route),
            new Row("modal, caught at show_modal", modal_caught_route),
            new Row("modal, let on to run", modal_uncaught_route),
        };
        return run_rows(rows);
    }
}

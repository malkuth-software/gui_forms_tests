// A C++ client's exception goes around the library, on every callback route.
//
// The class of defect: a callback route that is not behind the common call
// (a stray raw function pointer, a release in a destructor, an audio or
// content thread). On such a route the exception ends the process, is lost,
// or comes back from the wrong call. Each row of the tables below makes one
// route's callback throw and names the call that must return it; the checks
// are the same for every row:
//   - the call named returns the exception this row threw, of its own type;
//   - it is given back once;
//   - no parked copy is left when the row ends (live failures are counted).
// A new callback in the ABI gets a row here. Seven have none, since a client
// alone cannot make the library call them: a custom control's hit_test and
// semantics (input, an accessibility reader), a provider's read_cell_state
// (a grid's paint), a publication's grant, an audio stream's changed (a
// device lost), and a model tool's call and an inspect section's inspect (an
// MCP client).
//
// Modes:
//   library      the routes that need no window;
//   window       the routes of a running window; needs a display;
//   uncaught     an exception nobody catches after settle(write_report): must
//                end the process with the library's report
//                (cmake/expect_fail_fast.cmake).
//
// The boundary exists for clients of another C++ runtime: build it with the
// platform's own compiler too, where the host has one.

#include "gf_abi_callback_failures.hpp"

#include "gui_forms/c/gf_abi.h"
#include "gui_forms/c/gf_abi_classes.h"
#include "gui_forms/c/gf_callback_guard.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

namespace {

using gui_forms::abi::CallbackGuard;
using gui_forms::abi::GuardedCallback;
using gui_forms::abi::Uncaught;

std::uint32_t failures = 0U;

void require(const bool condition, const std::string_view route, const std::string_view message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %.*s: %.*s\n", static_cast<int>(route.size()), route.data(),
                     static_cast<int>(message.size()), message.data());
        failures = failures + 1U;
    }
}

// The client's exception: names its route and counts the live copies.
class RouteFailure final : public std::runtime_error {
public:
    explicit RouteFailure(const std::string_view route) : std::runtime_error(std::string(route)) {
        live.fetch_add(1);
    }
    RouteFailure(const RouteFailure& other) : std::runtime_error(other) { live.fetch_add(1); }
    RouteFailure& operator=(const RouteFailure&) = delete;
    ~RouteFailure() override { live.fetch_sub(1); }

    static std::atomic<int> live;
};
std::atomic<int> RouteFailure::live{0};

gf_utf8_view text_view(const std::string_view text) {
    gf_utf8_view view{};
    view.data = text.data();
    view.size = text.size();
    return view;
}

gf_value boolean_value(const bool value) {
    gf_value made{};
    made.struct_size = static_cast<std::uint32_t>(sizeof(made));
    made.kind = GF_VALUE_KIND_BOOLEAN;
    made.boolean = value ? 1U : 0U;
    return made;
}

gf_value number_value(const double number) {
    gf_value made{};
    made.struct_size = static_cast<std::uint32_t>(sizeof(made));
    made.kind = GF_VALUE_KIND_NUMBER;
    made.number = number;
    return made;
}

struct Tables final {
    gf_runtime_table runtime{};
    gf_objects_table objects{};
    gf_properties_table properties{};
    gf_events_table events{};
    gf_dispatch_table dispatch{};
    gf_windows_table windows{};
    gf_rules_table rules{};
    gf_classes_table classes{};
    gf_custom_controls_table custom_controls{};
    gf_bindings_table bindings{};
    gf_content_table content{};
    gf_subsurfaces_table subsurfaces{};
    gf_overlays_table overlays{};
    gf_automation_table automation{};
    gf_audio_table audio{};
    bool has_audio{};
};

template <typename Table>
bool load(const gf_table_id id, Table& table) {
    const gf_status loaded = gf_abi_get_table(id, GF_ABI_MAJOR, GF_ABI_MINOR, &table, sizeof(table));
    return loaded == GF_STATUS_OK;
}

bool load_all(Tables& tables) {
    // A library built without audio has no audio table.
    tables.has_audio = load(GF_TABLE_AUDIO, tables.audio);
    const bool loaded = load(GF_TABLE_RUNTIME, tables.runtime) && load(GF_TABLE_OBJECTS, tables.objects) && load(GF_TABLE_PROPERTIES, tables.properties) &&
                        load(GF_TABLE_EVENTS, tables.events) && load(GF_TABLE_DISPATCH, tables.dispatch) &&
                        load(GF_TABLE_WINDOWS, tables.windows) && load(GF_TABLE_RULES, tables.rules) &&
                        load(GF_TABLE_CLASSES, tables.classes) &&
                        load(GF_TABLE_CUSTOM_CONTROLS, tables.custom_controls) &&
                        load(GF_TABLE_BINDINGS, tables.bindings) && load(GF_TABLE_CONTENT, tables.content) &&
                        load(GF_TABLE_SUBSURFACES, tables.subsurfaces) &&
                        load(GF_TABLE_OVERLAYS, tables.overlays) &&
                        load(GF_TABLE_AUTOMATION, tables.automation);
    return loaded;
}

// One row under test. Its callbacks throw RouteFailure(name) while armed.
struct Route final {
    const Tables& tables;
    CallbackGuard guard;
    std::string_view name;
    std::atomic<bool> armed{true};
    // Callbacks that threw, and exceptions given back.
    std::atomic<std::uint32_t> thrown{0U};
    std::uint32_t returned{0U};

    // A status with the library's own words for it.
    std::string refusal(const gf_status status) const {
        std::string said(512U, '\0');
        gf_error_detail detail{};
        detail.struct_size = static_cast<std::uint32_t>(sizeof(detail));
        std::uint64_t required = 0U;
        const gf_status read = tables.runtime.error_detail(&detail, said.data(), said.size(), &required);
        said.resize(read == GF_STATUS_OK ? std::min<std::size_t>(said.size(), required) : 0U);
        return "status " + std::to_string(status) + " " + said;
    }

    void fail() {
        thrown.fetch_add(1U);
        throw RouteFailure(name);
    }
    void fail_if_armed() {
        if (armed.load()) {
            fail();
        }
    }

    // The call that must return the failure; `status` is its result.
    void expect_failure(const gf_status status) {
        // A refusal may carry the failure too, so any status can be right.
        if (thrown.load() == 0U) {
            require(false, name, "the callback ran: " + refusal(status));
            return;
        }
        bool caught = false;
        try {
            const gf_status settled = guard.settle(status);
            require(settled != GF_STATUS_CALLBACK_FAILED, name, "the failure is this module's");
        } catch (const RouteFailure& failure) {
            caught = std::string_view(failure.what()) == name;
            returned = returned + 1U;
        }
        require(caught, name, "the call returns the exception its callback threw");
        const gf_status again = guard.settle(GF_STATUS_CALLBACK_FAILED);
        require(again == GF_STATUS_CALLBACK_FAILED, name, "the exception is given back once");
    }

    // As expect_failure, over calls repeated until a failure on another
    // thread arrives; `call` answers the status of the next call.
    template <typename Call>
    void expect_failure_soon(const Call& call) {
        constexpr int attempts = 5000;
        for (int attempt = 0; attempt < attempts; ++attempt) {
            const gf_status status = call();
            if (status == GF_STATUS_CALLBACK_FAILED) {
                expect_failure(status);
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        require(false, name, "the failure arrives in time");
    }

    void expect_ok(const gf_status status, const std::string_view what) const {
        if (status == GF_STATUS_OK) {
            return;
        }
        require(false, name, std::string(what) + ": " + refusal(status));
    }

    // The row's name as a stable ID: its words joined by single hyphens.
    std::string stable_id() const {
        std::string id;
        for (const char letter : name) {
            const bool word = (letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9');
            if (word) {
                id.push_back(letter);
            } else if (!id.empty() && id.back() != '-') {
                id.push_back('-');
            }
        }
        return id;
    }
    gf_object create(const std::string_view type) const {
        gf_object made = 0U;
        const std::string id = stable_id();
        expect_ok(tables.objects.create(text_view(type), text_view(id), &made), "create the control");
        return made;
    }
    void release(const gf_object object) const { expect_ok(tables.objects.release(object), "release the object"); }
};

struct FailingHandler final {
    Route* route;
    void operator()(gf_event*) const { (*route).fail_if_armed(); }
};

gf_callback failing_callback(Route& route) {
    const gf_callback made = GuardedCallback<FailingHandler>::make(route.guard, FailingHandler{&route});
    return made;
}

struct FailBody final {
    Route& route;
    void operator()() const { route.fail_if_armed(); }
};

// A context that is the route itself, for the callbacks that are not a
// gf_callback.
void GF_CALL release_route(void* const context) {
    Route& route = *static_cast<Route*>(context);
    route.guard.run(FailBody{route});
}

gf_status set_checked(const Route& route, const gf_object check, const bool checked) {
    const gf_value value = boolean_value(checked);
    const gf_status set = route.tables.properties.set(check, text_view("checked"), &value);
    return set;
}

// ---------------------------------------------------------------------------
// Routes that need no window.

void event_route(Route& route) {
    const gf_object check = route.create("check_box");
    const gf_callback callback = failing_callback(route);
    gf_subscription subscription = 0U;
    route.expect_ok(route.tables.events.subscribe(check, text_view("checked_changed"), &callback, &subscription),
                    "subscribe");
    route.expect_failure(set_checked(route, check, true));
    route.expect_ok(route.tables.events.disconnect(subscription), "disconnect");
    route.release(check);
}

void property_route(Route& route) {
    const gf_object check = route.create("check_box");
    const gf_callback callback = failing_callback(route);
    gf_subscription subscription = 0U;
    route.expect_ok(route.tables.events.subscribe_property(check, text_view("checked"), &callback, &subscription),
                    "subscribe to the property");
    route.expect_failure(set_checked(route, check, true));
    route.expect_ok(route.tables.events.disconnect(subscription), "disconnect");
    route.release(check);
}

void posted_route(Route& route) {
    const gf_object label = route.create("label");
    const gf_callback callback = failing_callback(route);
    route.expect_ok(route.tables.dispatch.begin_invoke(label, &callback), "post");
    std::uint64_t invoked = 0U;
    route.expect_failure(route.tables.dispatch.run_pending(&invoked));
    require(invoked == 1U, route.name, "the call did its work");
    route.release(label);
}

void GF_CALL ignore_event(void*, gf_event*) {}

void callback_release_route(Route& route) {
    const gf_object check = route.create("check_box");
    gf_callback callback{};
    callback.struct_size = static_cast<std::uint32_t>(sizeof(callback));
    callback.invoke = &ignore_event;
    callback.release = &release_route;
    callback.context = &route;
    gf_subscription subscription = 0U;
    route.expect_ok(route.tables.events.subscribe(check, text_view("checked_changed"), &callback, &subscription),
                    "subscribe");
    route.expect_failure(route.tables.events.disconnect(subscription));
    route.release(check);
}

void rule_route(Route& route) {
    const gf_object root = route.create("panel");
    gf_object window = 0U;
    route.expect_ok(route.tables.windows.create(root, &window), "make a window");
    gf_object check = 0U;
    route.expect_ok(route.tables.objects.create(text_view("check_box"), text_view("rule.check"), &check), "create");
    route.expect_ok(route.tables.objects.insert_child(root, check, 0U), "insert");
    const gf_callback callback = failing_callback(route);
    gf_rule_action action{};
    action.struct_size = static_cast<std::uint32_t>(sizeof(action));
    action.kind = GF_RULE_ACTION_CALLBACK;
    action.callback = &callback;
    gf_rule rule{};
    rule.struct_size = static_cast<std::uint32_t>(sizeof(rule));
    rule.trigger = GF_RULE_TRIGGER_INTERACTION;
    rule.source = check;
    rule.interaction = text_view("checked_changed");
    rule.actions = &action;
    rule.action_count = 1U;
    gf_rule_token token = 0U;
    route.expect_ok(route.tables.rules.add(window, &rule, &token), "add the rule");
    route.expect_failure(set_checked(route, check, true));
    route.expect_ok(route.tables.rules.remove(token), "remove the rule");
    route.release(check);
    route.release(window);
    route.release(root);
}

void GF_CALL failing_entry(void* const instance, gf_object, gf_event*, gf_base_raiser) {
    release_route(instance);
}

void GF_CALL quiet_release(void*) {}

gf_object make_hooked(Route& route, void (GF_CALL* const release)(void* instance), const gf_hook_entry entry) {
    gf_control_hooks segment{};
    segment.struct_size = static_cast<std::uint32_t>(sizeof(segment));
    segment.class_id = GF_CLASS_CONTROL;
    segment.on_enabled_changed = entry;
    gf_button_base_class table{};
    table.header.struct_size = static_cast<std::uint32_t>(sizeof(gf_class_header));
    table.header.abi_minor = GF_ABI_MINOR;
    table.header.class_id = GF_CLASS_BUTTON_BASE;
    table.header.segment_count = 1U;
    table.header.release = release;
    table.control = &segment;
    gf_object made = 0U;
    const std::string id = route.stable_id();
    route.expect_ok(route.tables.classes.create(&table.header, text_view(id), &route, &made),
                    "create from a class table");
    return made;
}

void class_entry_route(Route& route) {
    const gf_object button = make_hooked(route, &quiet_release, &failing_entry);
    const gf_value off = boolean_value(false);
    route.expect_failure(route.tables.properties.set(button, text_view("enabled"), &off));
    route.release(button);
}

void class_release_route(Route& route) {
    const gf_object button = make_hooked(route, &release_route, nullptr);
    route.expect_failure(route.tables.objects.release(button));
}

// A custom control with one number property. Every callback is the route's;
// `failing` says which one throws.
enum class CustomCallback { paint, get, set, measure, release };

struct CustomClient final {
    Route& route;
    CustomCallback failing;
    double value{1.0};

    void fail_when(const CustomCallback callback) const {
        if (callback == failing) {
            route.fail_if_armed();
        }
    }
};

struct CustomBody final {
    const CustomClient& client;
    CustomCallback callback;
    void operator()() const { client.fail_when(callback); }
};
struct CustomAnswer final {
    const CustomClient& client;
    CustomCallback callback;
    gf_status operator()() const {
        client.fail_when(callback);
        return GF_STATUS_OK;
    }
};

void GF_CALL custom_paint(void* const context, gf_object, const gf_paint_target*) {
    const CustomClient& client = *static_cast<const CustomClient*>(context);
    client.route.guard.run(CustomBody{client, CustomCallback::paint});
}
gf_status GF_CALL custom_get(void* const context, gf_object, std::uint64_t, gf_value* const value) {
    const CustomClient& client = *static_cast<const CustomClient*>(context);
    (*value).kind = GF_VALUE_KIND_NUMBER;
    (*value).number = client.value;
    const gf_status answered =
        client.route.guard.answer(GF_STATUS_INTERNAL, CustomAnswer{client, CustomCallback::get});
    return answered;
}
gf_status GF_CALL custom_set(void* const context, gf_object, std::uint64_t, const gf_value* const value) {
    CustomClient& client = *static_cast<CustomClient*>(context);
    client.value = (*value).number;
    const gf_status answered =
        client.route.guard.answer(GF_STATUS_INTERNAL, CustomAnswer{client, CustomCallback::set});
    return answered;
}
gf_status GF_CALL custom_measure(void* const context, gf_object, gf_logical_size, gf_logical_size* const preferred) {
    const CustomClient& client = *static_cast<const CustomClient*>(context);
    (*preferred).width = 40.0;
    (*preferred).height = 20.0;
    const gf_status answered =
        client.route.guard.answer(GF_STATUS_INTERNAL, CustomAnswer{client, CustomCallback::measure});
    return answered;
}
void GF_CALL custom_release(void* const context) {
    const CustomClient& client = *static_cast<const CustomClient*>(context);
    client.route.guard.run(CustomBody{client, CustomCallback::release});
}

gf_object make_custom(CustomClient& client) {
    gf_custom_property property{};
    property.name = text_view("dial_value");
    property.kind = GF_VALUE_KIND_NUMBER;
    gf_custom_layout_callbacks layout{};
    layout.struct_size = static_cast<std::uint32_t>(sizeof(layout));
    layout.measure = &custom_measure;
    gf_custom_control_spec spec{};
    spec.struct_size = static_cast<std::uint32_t>(sizeof(spec));
    spec.base = GF_CUSTOM_BASE_USER_CONTROL;
    spec.property_size = static_cast<std::uint32_t>(sizeof(property));
    spec.properties = &property;
    spec.property_count = 1U;
    spec.callbacks.struct_size = static_cast<std::uint32_t>(sizeof(spec.callbacks));
    spec.callbacks.context = &client;
    spec.callbacks.paint = &custom_paint;
    spec.callbacks.get_property = &custom_get;
    spec.callbacks.set_property = &custom_set;
    spec.callbacks.release = &custom_release;
    spec.layout = &layout;
    gf_object made = 0U;
    const std::string id = client.route.stable_id() + ".control";
    client.route.expect_ok(client.route.tables.custom_controls.create(&spec, text_view(id), &made),
                           "create the custom control");
    return made;
}

void custom_get_route(Route& route) {
    CustomClient client{route, CustomCallback::get};
    const gf_object control = make_custom(client);
    gf_value value{};
    value.struct_size = static_cast<std::uint32_t>(sizeof(value));
    std::uint64_t required = 0U;
    route.expect_failure(
        route.tables.properties.get(control, text_view("dial_value"), &value, nullptr, 0U, &required));
    route.release(control);
}
void custom_set_route(Route& route) {
    CustomClient client{route, CustomCallback::set};
    const gf_object control = make_custom(client);
    const gf_value value = number_value(4.0);
    route.expect_failure(route.tables.properties.set(control, text_view("dial_value"), &value));
    route.release(control);
}
void custom_release_route(Route& route) {
    CustomClient client{route, CustomCallback::release};
    const gf_object control = make_custom(client);
    route.expect_failure(route.tables.objects.release(control));
}

// A binding provider of three rows; `failing` says which callback throws.
enum class ProviderCallback {
    row_count,
    read_value,
    read_stable_id,
    write_value,
    insert_row,
    remove_rows,
    sort,
    filter,
    release
};

struct ProviderClient final {
    Route& route;
    ProviderCallback failing;

    void fail_when(const ProviderCallback callback) const {
        if (callback == failing) {
            route.fail_if_armed();
        }
    }
};
struct ProviderAnswer final {
    const ProviderClient& client;
    ProviderCallback callback;
    gf_status operator()() const {
        client.fail_when(callback);
        return GF_STATUS_OK;
    }
};
gf_status provider_answer(void* const context, const ProviderCallback callback) {
    const ProviderClient& client = *static_cast<const ProviderClient*>(context);
    const gf_status answered = client.route.guard.answer(GF_STATUS_INTERNAL, ProviderAnswer{client, callback});
    return answered;
}
gf_status GF_CALL provider_row_count(void* const context, std::uint64_t* const count) {
    *count = 3U;
    return provider_answer(context, ProviderCallback::row_count);
}
gf_status GF_CALL provider_read(void* const context, const std::uint64_t row, std::uint64_t, gf_value* const value) {
    (*value).kind = GF_VALUE_KIND_NUMBER;
    (*value).number = static_cast<double>(row);
    return provider_answer(context, ProviderCallback::read_value);
}
gf_status GF_CALL provider_stable_id(void* const context, const std::uint64_t row, gf_utf8_view* const stable_id) {
    constexpr std::string_view names[] = {"row.0", "row.1", "row.2"};
    if (row >= 3U) {
        return GF_STATUS_NOT_FOUND;
    }
    *stable_id = text_view(names[row]);
    return provider_answer(context, ProviderCallback::read_stable_id);
}
gf_status GF_CALL provider_write(void* const context, std::uint64_t, std::uint64_t, const gf_value*,
                                 std::uint32_t* const accepted, gf_utf8_view*) {
    *accepted = 1U;
    return provider_answer(context, ProviderCallback::write_value);
}
gf_status GF_CALL provider_sort(void* const context, const gf_binding_sort_key*, std::uint64_t) {
    return provider_answer(context, ProviderCallback::sort);
}
gf_status GF_CALL provider_filter(void* const context, const gf_binding_predicate*, std::uint64_t) {
    return provider_answer(context, ProviderCallback::filter);
}
gf_status GF_CALL provider_insert(void* const context, std::uint64_t, gf_utf8_view, const gf_value*, std::uint64_t,
                                  std::uint32_t* const accepted) {
    *accepted = 1U;
    return provider_answer(context, ProviderCallback::insert_row);
}
gf_status GF_CALL provider_remove(void* const context, std::uint64_t, std::uint64_t, std::uint32_t* const accepted) {
    *accepted = 1U;
    return provider_answer(context, ProviderCallback::remove_rows);
}
void GF_CALL provider_release(void* const context) {
    static_cast<void>(provider_answer(context, ProviderCallback::release));
}

void provider_route(Route& route, const ProviderCallback failing) {
    ProviderClient client{route, failing};
    route.armed.store(false);
    const gf_object root = route.create("panel");
    gf_object window = 0U;
    route.expect_ok(route.tables.windows.create(root, &window), "make a window");
    gf_create_arguments arguments{};
    arguments.struct_size = static_cast<std::uint32_t>(sizeof(arguments));
    arguments.owner = window;
    gf_object source = 0U;
    route.expect_ok(route.tables.objects.create_with(text_view("binding_source"), text_view("provider.source"),
                                                     &arguments, &source),
                    "create the source");
    gf_binding_column column{};
    column.struct_size = static_cast<std::uint32_t>(sizeof(column));
    column.kind = GF_VALUE_KIND_NUMBER;
    column.name = text_view("amount");
    gf_binding_provider_callbacks callbacks{};
    callbacks.struct_size = static_cast<std::uint32_t>(sizeof(callbacks));
    callbacks.flags = GF_BINDING_PROVIDER_SORTS | GF_BINDING_PROVIDER_FILTERS | GF_BINDING_PROVIDER_INSERTS |
                      GF_BINDING_PROVIDER_REMOVES;
    callbacks.context = &client;
    callbacks.row_count = &provider_row_count;
    callbacks.read_value = &provider_read;
    callbacks.read_stable_id = &provider_stable_id;
    callbacks.write_value = &provider_write;
    callbacks.insert_row = &provider_insert;
    callbacks.remove_rows = &provider_remove;
    callbacks.apply_sort = &provider_sort;
    callbacks.apply_filter = &provider_filter;
    callbacks.release = &provider_release;
    std::uint64_t provider = 0U;
    route.expect_ok(route.tables.bindings.set_provider(source, &column, 1U, &callbacks, &provider),
                    "bind the provider");
    std::uint64_t generation = 0U;
    std::uint64_t count = 0U;
    route.expect_ok(route.tables.bindings.generation(source, &generation, &count), "read the generation");
    route.armed.store(true);

    gf_value value = number_value(7.0);
    std::uint32_t accepted = 9U;
    std::uint64_t required = 0U;
    gf_binding_sort_key key{};
    key.struct_size = static_cast<std::uint32_t>(sizeof(key));
    key.column = text_view("amount");
    key.direction = GF_BINDING_SORT_DESCENDING;
    gf_binding_predicate predicate{};
    predicate.struct_size = static_cast<std::uint32_t>(sizeof(predicate));
    predicate.op = GF_BINDING_PREDICATE_GREATER;
    predicate.column = text_view("amount");
    predicate.operand = &value;
    gf_binding_field field{};
    field.name = text_view("amount");
    field.value = &value;
    gf_binding_record record{};
    record.struct_size = static_cast<std::uint32_t>(sizeof(record));
    record.editable = 1U;
    record.stable_id = text_view("row.new");
    record.fields = &field;
    record.field_count = 1U;
    std::uint32_t removed = 0U;
    switch (failing) {
    case ProviderCallback::row_count:
    case ProviderCallback::read_stable_id:
        route.expect_failure(route.tables.bindings.notify(provider, GF_BINDING_NOTIFY_RESET, 0U, 0U, 0U));
        break;
    case ProviderCallback::read_value:
        route.expect_failure(route.tables.bindings.read_cell(source, generation, 2U, 0U, &value, nullptr, 0U,
                                                             &required));
        break;
    case ProviderCallback::write_value:
        route.expect_failure(
            route.tables.bindings.set_current_field(source, text_view("amount"), &value, &accepted));
        require(accepted == 0U, route.name, "a write that failed part way is not accepted");
        break;
    case ProviderCallback::insert_row:
        route.expect_failure(route.tables.bindings.insert_record(source, 0U, &record));
        break;
    case ProviderCallback::remove_rows:
        route.expect_failure(route.tables.bindings.remove_record(source, 0U, &removed));
        break;
    case ProviderCallback::sort:
        route.expect_failure(route.tables.bindings.set_sort(source, &key, 1U));
        break;
    case ProviderCallback::filter:
        route.expect_failure(route.tables.bindings.set_filter(source, &predicate, 1U));
        break;
    case ProviderCallback::release:
        route.expect_failure(route.tables.objects.dispose(source));
        break;
    default:
        require(false, route.name, "a provider callback with no case");
        break;
    }
    route.armed.store(false);
    route.release(source);
    route.release(window);
    route.release(root);
}
void provider_row_count_route(Route& route) { provider_route(route, ProviderCallback::row_count); }
void provider_read_value_route(Route& route) { provider_route(route, ProviderCallback::read_value); }
void provider_stable_id_route(Route& route) { provider_route(route, ProviderCallback::read_stable_id); }
void provider_write_route(Route& route) { provider_route(route, ProviderCallback::write_value); }
void provider_insert_route(Route& route) { provider_route(route, ProviderCallback::insert_row); }
void provider_remove_route(Route& route) { provider_route(route, ProviderCallback::remove_rows); }
void provider_sort_route(Route& route) { provider_route(route, ProviderCallback::sort); }
void provider_filter_route(Route& route) { provider_route(route, ProviderCallback::filter); }
void provider_release_route(Route& route) { provider_route(route, ProviderCallback::release); }

struct ProgramRunningCall final {
    const Tables& tables;
    gf_object surface;
    gf_status operator()() const {
        std::uint32_t running = 0U;
        const gf_status asked = tables.content.program_running(surface, &running);
        return asked;
    }
};

void content_program_route(Route& route) {
    const gf_object surface = route.create("content_surface");
    gf_content_program program{};
    program.struct_size = static_cast<std::uint32_t>(sizeof(program));
    program.run = failing_callback(route);
    // The program may end before start_program returns; either call may be
    // the one about its surface that returns the failure.
    const gf_status started = route.tables.content.start_program(surface, &program);
    if (started == GF_STATUS_CALLBACK_FAILED) {
        route.expect_failure(started);
    } else {
        route.expect_ok(started, "start the program");
        route.expect_failure_soon(ProgramRunningCall{route.tables, surface});
    }
    route.expect_ok(route.tables.content.terminate(surface), "reap the program");
    route.release(surface);
}

struct AudioAnswer final {
    Route& route;
    gf_audio_block_answer operator()() const {
        route.fail_if_armed();
        return GF_AUDIO_CARRY_ON;
    }
};
gf_audio_block_answer GF_CALL failing_process(void* const context, const gf_audio_block*, const float*, float*) {
    const Route& route = *static_cast<const Route*>(context);
    const gf_audio_block_answer answered =
        route.guard.answer(GF_AUDIO_ABORT, AudioAnswer{*static_cast<Route*>(context)});
    return answered;
}
gf_audio_block_answer GF_CALL quiet_process(void*, const gf_audio_block*, const float*, float*) {
    return GF_AUDIO_CARRY_ON;
}

gf_audio_stream open_audio(const Route& route, const gf_audio_stream_callbacks& callbacks) {
    gf_audio_stream_config config{};
    config.struct_size = static_cast<std::uint32_t>(sizeof(config));
    config.backend = GF_AUDIO_BACKEND_NULL;
    config.output_channels = 2U;
    gf_audio_stream stream = 0U;
    route.expect_ok(route.tables.audio.open_stream(&config, &callbacks, &stream), "open a stream");
    return stream;
}

struct StreamStateCall final {
    const Tables& tables;
    gf_audio_stream stream;
    gf_status operator()() const {
        gf_audio_stream_state state = GF_AUDIO_STREAM_STOPPED;
        const gf_status asked = tables.audio.state(stream, &state);
        return asked;
    }
};

void audio_process_route(Route& route) {
    if (!route.tables.has_audio) {
        return;
    }
    gf_audio_stream_callbacks callbacks{};
    callbacks.struct_size = static_cast<std::uint32_t>(sizeof(callbacks));
    callbacks.context = &route;
    callbacks.process = &failing_process;
    const gf_audio_stream stream = open_audio(route, callbacks);
    const gf_status started = route.tables.audio.start(stream);
    if (started == GF_STATUS_CALLBACK_FAILED) {
        route.expect_failure(started);
    } else {
        route.expect_ok(started, "start the stream");
        route.expect_failure_soon(StreamStateCall{route.tables, stream});
    }
    require(route.thrown.load() == 1U, route.name, "no block runs after one failed");
    route.expect_ok(route.tables.audio.close(stream), "close the stream");
}

void audio_release_route(Route& route) {
    if (!route.tables.has_audio) {
        return;
    }
    gf_audio_stream_callbacks callbacks{};
    callbacks.struct_size = static_cast<std::uint32_t>(sizeof(callbacks));
    callbacks.context = &route;
    callbacks.process = &quiet_process;
    callbacks.release = &release_route;
    const gf_audio_stream stream = open_audio(route, callbacks);
    route.expect_failure(route.tables.audio.close(stream));
}

void GF_CALL ignore_tool_call(void*, const gf_automation_tool_call*) {}
void GF_CALL ignore_inspect_call(void*, const gf_automation_inspect_call*) {}

void tool_release_route(Route& route) {
    gf_automation_tool tool{};
    tool.struct_size = static_cast<std::uint32_t>(sizeof(tool));
    tool.access = GF_AUTOMATION_TOOL_READ_ONLY;
    tool.name = text_view("callback_failures_tool");
    tool.description = text_view("fails when released");
    tool.context = &route;
    tool.call = &ignore_tool_call;
    tool.release = &release_route;
    const gf_status registered = route.tables.automation.register_tool(&tool);
    if (registered == GF_STATUS_UNSUPPORTED_CAPABILITY) {
        return;
    }
    route.expect_ok(registered, "register the tool");
    route.expect_failure(route.tables.automation.unregister_tool(tool.name));
}

void section_release_route(Route& route) {
    gf_automation_inspect_section section{};
    section.struct_size = static_cast<std::uint32_t>(sizeof(section));
    section.name = text_view("callback_failures_section");
    section.description = text_view("fails when released");
    section.context = &route;
    section.inspect = &ignore_inspect_call;
    section.release = &release_route;
    const gf_status registered = route.tables.automation.register_inspect_section(&section);
    if (registered == GF_STATUS_UNSUPPORTED_CAPABILITY) {
        return;
    }
    route.expect_ok(registered, "register the section");
    route.expect_failure(route.tables.automation.unregister_inspect_section(section.name));
}

// A handler that makes a library call whose own callback throws, and lets the
// exception on: it crosses two callbacks and keeps one report.
struct NestedHandler final {
    Route* route;
    gf_object inner;
    void operator()(gf_event*) const {
        const gf_status status = set_checked(*route, inner, true);
        static_cast<void>((*route).guard.settle(status));
    }
};

void nested_route(Route& route) {
    const gf_object outer = route.create("check_box");
    gf_object inner = 0U;
    route.expect_ok(route.tables.objects.create(text_view("check_box"), text_view("nested.inner"), &inner), "create");
    const gf_callback inner_callback = failing_callback(route);
    const gf_callback outer_callback =
        GuardedCallback<NestedHandler>::make(route.guard, NestedHandler{&route, inner});
    gf_subscription first = 0U;
    gf_subscription second = 0U;
    route.expect_ok(route.tables.events.subscribe(inner, text_view("checked_changed"), &inner_callback, &first),
                    "subscribe the inner one");
    route.expect_ok(route.tables.events.subscribe(outer, text_view("checked_changed"), &outer_callback, &second),
                    "subscribe the outer one");
    route.expect_failure(set_checked(route, outer, true));
    require(route.thrown.load() == 1U, route.name, "one exception crossed both callbacks");
    route.expect_ok(route.tables.events.disconnect(first), "disconnect");
    route.expect_ok(route.tables.events.disconnect(second), "disconnect");
    route.release(inner);
    route.release(outer);
}

void second_module_route(Route& route) {
    const gf_object label = route.create("label");
    gf_callback theirs{};
    route.expect_ok(gf_second_module_failing_callback(&theirs), "the second module's callback");
    route.expect_ok(route.tables.dispatch.begin_invoke(label, &theirs), "post the second module's callback");
    std::uint64_t invoked = 0U;
    const gf_status ran = route.tables.dispatch.run_pending(&invoked);
    require(ran == GF_STATUS_CALLBACK_FAILED, route.name, "the call says a callback failed");
    const gf_status here = route.guard.settle(ran);
    require(here == GF_STATUS_CALLBACK_FAILED, route.name, "this module cannot take another's exception");
    std::uint32_t caught = 0U;
    static_cast<void>(gf_second_module_settle(ran, &caught));
    require(caught == 1U, route.name, "the module that threw takes it");

    const gf_callback ours = failing_callback(route);
    route.expect_ok(route.tables.dispatch.begin_invoke(label, &ours), "post this module's callback");
    const gf_status ran_ours = route.tables.dispatch.run_pending(&invoked);
    const gf_status there = gf_second_module_settle(ran_ours, &caught);
    require(there == GF_STATUS_CALLBACK_FAILED && caught == 1U, route.name, "nor can the second take this one's");
    route.expect_failure(ran_ours);
    route.release(label);
}

// ---------------------------------------------------------------------------
// Routes of a running window: the failure ends the event loop that ran it.

struct RunClient final {
    Route& route;
    // Asks the window to close once ready, for the closing and closed rows.
    bool closes{};
    std::uint32_t closed{};
    // Posted from ready when it has an invoke.
    gf_callback step{};
};

struct ReadyHandler final {
    RunClient* client;
    void operator()(gf_event* const event) const {
        const Tables& tables = (*client).route.tables;
        if ((*client).step.invoke != nullptr) {
            static_cast<void>((*client).route.guard.settle(
                tables.dispatch.begin_invoke((*event).sender, &(*client).step)));
        }
        if ((*client).closes) {
            static_cast<void>((*client).route.guard.settle(tables.windows.request_close((*event).sender)));
        }
    }
};
struct ClosedHandler final {
    RunClient* client;
    void operator()(gf_event*) const { (*client).closed = (*client).closed + 1U; }
};
// Would keep the window open for good.
struct RefusingHandler final {
    void operator()(gf_event* const event) const { (*event).cancel = 1U; }
};

gf_run_options run_options(const std::string_view title) {
    gf_run_options options{};
    options.struct_size = static_cast<std::uint32_t>(sizeof(options));
    options.title = text_view(title);
    options.width = 240.0;
    options.height = 160.0;
    return options;
}

// Runs `root` with a posted step that fails and a closing that refuses.
void run_with_step(Route& route, const gf_object root, const gf_callback& step) {
    RunClient client{route};
    client.step = step;
    const gf_callback ready = GuardedCallback<ReadyHandler>::make(route.guard, ReadyHandler{&client});
    const gf_callback closing = GuardedCallback<RefusingHandler>::make(route.guard, RefusingHandler{});
    const gf_callback closed = GuardedCallback<ClosedHandler>::make(route.guard, ClosedHandler{&client});
    gf_run_options options = run_options(route.name);
    options.ready = &ready;
    options.closing = &closing;
    options.closed = &closed;
    route.expect_failure(route.tables.windows.run(root, &options));
    require(client.closed == 1U, route.name, "closed ran, and a refusing closing kept nothing open");
}

void run_posted_route(Route& route) {
    const gf_object root = route.create("panel");
    run_with_step(route, root, failing_callback(route));
    route.release(root);
}

void run_ready_route(Route& route) {
    const gf_object root = route.create("panel");
    const gf_callback ready = failing_callback(route);
    gf_run_options options = run_options(route.name);
    options.ready = &ready;
    route.expect_failure(route.tables.windows.run(root, &options));
    route.release(root);
}

void run_closing_route(Route& route) {
    const gf_object root = route.create("panel");
    RunClient client{route, true};
    const gf_callback ready = GuardedCallback<ReadyHandler>::make(route.guard, ReadyHandler{&client});
    const gf_callback closing = failing_callback(route);
    gf_run_options options = run_options(route.name);
    options.ready = &ready;
    options.closing = &closing;
    route.expect_failure(route.tables.windows.run(root, &options));
    route.release(root);
}

void run_closed_route(Route& route) {
    const gf_object root = route.create("panel");
    RunClient client{route, true};
    const gf_callback ready = GuardedCallback<ReadyHandler>::make(route.guard, ReadyHandler{&client});
    const gf_callback closed = failing_callback(route);
    gf_run_options options = run_options(route.name);
    options.ready = &ready;
    options.closed = &closed;
    route.expect_failure(route.tables.windows.run(root, &options));
    route.release(root);
}

// The main window's step opens a modal window whose own step fails.
struct ModalStep final {
    Route* route;
    gf_object modal_root;
    // Whether the failure is caught at show_modal or let on to run.
    bool caught_here;
    bool* run_went_on;
    void operator()(gf_event* const event) const {
        RunClient client{*route};
        client.step = failing_callback(*route);
        const gf_callback ready = GuardedCallback<ReadyHandler>::make((*route).guard, ReadyHandler{&client});
        const gf_callback closing = GuardedCallback<RefusingHandler>::make((*route).guard, RefusingHandler{});
        gf_owned_window_options options{};
        options.struct_size = static_cast<std::uint32_t>(sizeof(options));
        options.title = text_view("GUI.Forms modal failure");
        options.width = 200.0;
        options.height = 120.0;
        options.ready = &ready;
        options.closing = &closing;
        gf_dialog_result_code result = 0U;
        const gf_status shown = (*route).tables.windows.show_modal(modal_root, &options, &result);
        if (!caught_here) {
            static_cast<void>((*route).guard.settle(shown));
            return;
        }
        (*route).expect_failure(shown);
        *run_went_on = true;
        static_cast<void>((*route).guard.settle((*route).tables.windows.request_close((*event).sender)));
    }
};

void modal_route(Route& route, const bool caught_here) {
    const gf_object root = route.create("panel");
    gf_object modal_root = 0U;
    route.expect_ok(route.tables.objects.create(text_view("panel"), text_view("modal.root"), &modal_root), "create");
    bool run_went_on = false;
    const gf_callback step =
        GuardedCallback<ModalStep>::make(route.guard, ModalStep{&route, modal_root, caught_here, &run_went_on});
    if (caught_here) {
        RunClient client{route};
        client.step = step;
        const gf_callback ready = GuardedCallback<ReadyHandler>::make(route.guard, ReadyHandler{&client});
        gf_run_options options = run_options(route.name);
        options.ready = &ready;
        route.expect_ok(route.tables.windows.run(root, &options), "the run goes on to its own end");
        require(run_went_on, route.name, "only the modal loop ended");
    } else {
        run_with_step(route, root, step);
    }
    route.release(modal_root);
    route.release(root);
}
void modal_caught_route(Route& route) { modal_route(route, true); }
void modal_uncaught_route(Route& route) { modal_route(route, false); }

// Opens and closes an overlay whose event callback fails: the call that raises
// the first event returns the failure.
struct OverlayStep final {
    Route* route;
    gf_object anchor;
    gf_object content;
    void operator()(gf_event* const event) const {
        const Tables& tables = (*route).tables;
        const gf_callback events = failing_callback(*route);
        gf_anchored_overlay_options options{};
        options.struct_size = static_cast<std::uint32_t>(sizeof(options));
        options.width = 80.0;
        options.height = 40.0;
        options.events = &events;
        const gf_status opened = tables.overlays.open_anchored(anchor, content, &options);
        const gf_status raised = opened == GF_STATUS_OK ? tables.overlays.close_anchored(content) : opened;
        (*route).expect_failure(raised);
        static_cast<void>((*route).guard.settle(tables.windows.request_close((*event).sender)));
    }
};

void overlay_route(Route& route) {
    const gf_object root = route.create("panel");
    gf_object anchor = 0U;
    gf_object content = 0U;
    route.expect_ok(route.tables.objects.create(text_view("button"), text_view("overlay.anchor"), &anchor), "create");
    route.expect_ok(route.tables.objects.create(text_view("panel"), text_view("overlay.content"), &content), "create");
    route.expect_ok(route.tables.objects.insert_child(root, anchor, 0U), "insert the anchor");
    RunClient client{route};
    client.step = GuardedCallback<OverlayStep>::make(route.guard, OverlayStep{&route, anchor, content});
    const gf_callback ready = GuardedCallback<ReadyHandler>::make(route.guard, ReadyHandler{&client});
    gf_run_options options = run_options(route.name);
    options.ready = &ready;
    route.expect_ok(route.tables.windows.run(root, &options), "the run goes on to its own end");
    route.release(content);
    route.release(anchor);
    route.release(root);
}

void custom_window_route(Route& route, const CustomCallback failing) {
    CustomClient client{route, failing};
    const gf_object root = route.create("panel");
    const gf_object control = make_custom(client);
    gf_value bounds{};
    bounds.struct_size = static_cast<std::uint32_t>(sizeof(bounds));
    bounds.kind = GF_VALUE_KIND_RECTANGLE;
    bounds.rectangle.width = 80.0;
    bounds.rectangle.height = 40.0;
    route.expect_ok(route.tables.properties.set(control, text_view("bounds"), &bounds), "give it bounds");
    const gf_value automatic = boolean_value(true);
    static_cast<void>(route.tables.properties.set(control, text_view("auto_size"), &automatic));
    const gf_status inserted = route.tables.objects.insert_child(root, control, 0U);
    if (inserted == GF_STATUS_CALLBACK_FAILED) {
        // Measured as it joined the tree.
        route.expect_failure(inserted);
    } else {
        route.expect_ok(inserted, "insert it");
        const gf_run_options options = run_options(route.name);
        route.expect_failure(route.tables.windows.run(root, &options));
    }
    route.armed.store(false);
    route.release(control);
    route.release(root);
}
void custom_paint_route(Route& route) { custom_window_route(route, CustomCallback::paint); }
void custom_measure_route(Route& route) { custom_window_route(route, CustomCallback::measure); }

// Polls the host from a posted callback until its content's failure arrives.
struct SubSurfacePoll final {
    Route* route;
    gf_object host;
    int* polls;
    void operator()(gf_event* const event) const {
        gf_subsurface_state state = GF_SUBSURFACE_STATE_STOPPED;
        const gf_status asked = (*route).tables.subsurfaces.state(host, &state);
        constexpr int poll_limit = 5000;
        *polls = *polls + 1;
        if (asked == GF_STATUS_CALLBACK_FAILED || *polls == poll_limit) {
            (*route).expect_failure(asked);
            static_cast<void>((*route).tables.windows.request_close((*event).sender));
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        const gf_callback again = GuardedCallback<SubSurfacePoll>::make((*route).guard, *this);
        static_cast<void>((*route).tables.dispatch.begin_invoke((*event).sender, &again));
    }
};

void sub_surface_build_route(Route& route) {
    const gf_object root = route.create("panel");
    gf_object host = 0U;
    route.expect_ok(route.tables.objects.create(text_view("sub_surface_host"), text_view("failure.host"), &host),
                    "create the host");
    route.expect_ok(route.tables.objects.insert_child(root, host, 0U), "insert the host");
    gf_value bounds{};
    bounds.struct_size = static_cast<std::uint32_t>(sizeof(bounds));
    bounds.kind = GF_VALUE_KIND_RECTANGLE;
    bounds.rectangle.width = 120.0;
    bounds.rectangle.height = 80.0;
    route.expect_ok(route.tables.properties.set(host, text_view("bounds"), &bounds), "give it bounds");
    gf_subsurface_content content{};
    content.struct_size = static_cast<std::uint32_t>(sizeof(content));
    content.build = failing_callback(route);
    route.expect_ok(route.tables.subsurfaces.set_content(host, &content), "set the content");
    int polls = 0;
    RunClient client{route};
    client.step = GuardedCallback<SubSurfacePoll>::make(route.guard, SubSurfacePoll{&route, host, &polls});
    const gf_callback ready = GuardedCallback<ReadyHandler>::make(route.guard, ReadyHandler{&client});
    gf_run_options options = run_options(route.name);
    options.ready = &ready;
    route.expect_ok(route.tables.windows.run(root, &options), "only the content ended, not the run");
    route.release(host);
    route.release(root);
}

// ---------------------------------------------------------------------------

struct RouteCase final {
    std::string_view name;
    void (*exercise)(Route& route);
};

constexpr RouteCase library_routes[] = {
    {"event subscription", &event_route},
    {"property subscription", &property_route},
    {"posted callback", &posted_route},
    {"callback release", &callback_release_route},
    {"rule action", &rule_route},
    {"class entry", &class_entry_route},
    {"class release", &class_release_route},
    {"custom get_property", &custom_get_route},
    {"custom set_property", &custom_set_route},
    {"custom release", &custom_release_route},
    {"provider row_count", &provider_row_count_route},
    {"provider read_value", &provider_read_value_route},
    {"provider read_stable_id", &provider_stable_id_route},
    {"provider write_value", &provider_write_route},
    {"provider insert_row", &provider_insert_route},
    {"provider remove_rows", &provider_remove_route},
    {"provider apply_sort", &provider_sort_route},
    {"provider apply_filter", &provider_filter_route},
    {"provider release", &provider_release_route},
    {"content program", &content_program_route},
    {"audio process", &audio_process_route},
    {"audio release", &audio_release_route},
    {"tool release", &tool_release_route},
    {"inspect section release", &section_release_route},
    {"nested callbacks", &nested_route},
    {"second module", &second_module_route},
};

constexpr RouteCase window_routes[] = {
    {"run ready", &run_ready_route},
    {"run posted callback", &run_posted_route},
    {"run closing", &run_closing_route},
    {"run closed", &run_closed_route},
    {"modal, caught at show_modal", &modal_caught_route},
    {"modal, let on to run", &modal_uncaught_route},
    {"anchored overlay event", &overlay_route},
    {"custom paint", &custom_paint_route},
    {"custom measure", &custom_measure_route},
    {"sub-surface build", &sub_surface_build_route},
};

template <std::size_t Count>
void run_routes(const Tables& tables, const CallbackGuard& guard, const RouteCase (&cases)[Count]) {
    for (const RouteCase& row : cases) {
        Route route{tables, guard, row.name};
        row.exercise(route);
        // settle keeps the last exception it gave back (its report); an
        // ordinary call here drops a failure a row left behind.
        std::uint64_t invoked = 0U;
        static_cast<void>(tables.dispatch.run_pending(&invoked));
        require(RouteFailure::live.load() <= 1, row.name, "no parked exception is left");
    }
}

// An exception nobody catches: the client's runtime ends the process, after
// the library's report.
int uncaught(const Tables& tables, const CallbackGuard& guard) {
    Route route{tables, guard, "uncaught posted callback"};
    const gf_object label = route.create("label");
    const gf_callback callback = failing_callback(route);
    route.expect_ok(tables.dispatch.begin_invoke(label, &callback), "post");
    std::uint64_t invoked = 0U;
    const gf_status ran = tables.dispatch.run_pending(&invoked);
    static_cast<void>(guard.settle(ran, Uncaught::write_report));
    return EXIT_FAILURE;
}

} // namespace

int main(const int argc, char** const argv) {
    const std::string_view mode = argc == 2 ? argv[1] : "";
    Tables tables;
    if (!load_all(tables)) {
        std::fprintf(stderr, "FAIL: the tables did not load\n");
        return EXIT_FAILURE;
    }
    CallbackGuard guard;
    require(CallbackGuard::negotiate(guard) == GF_STATUS_OK && guard.carries_failures(), "guard",
            "the library carries failures");
    if (mode == "library") {
        // An older library's table: the guard carries nothing and settles
        // nothing, so an exception goes on as before 1.11.
        gf_dispatch_table older = tables.dispatch;
        older.struct_size = static_cast<std::uint32_t>(offsetof(gf_dispatch_table, callback_failed));
        require(!CallbackGuard::adopt(older).carries_failures(), "guard", "an older library carries none");
        run_routes(tables, guard, library_routes);
    } else if (mode == "window") {
        run_routes(tables, guard, window_routes);
    } else if (mode == "uncaught") {
        const int left = uncaught(tables, guard);
        return left;
    } else {
        std::fprintf(stderr, "usage: gui_forms_abi_callback_failures library|window|uncaught\n");
        return EXIT_FAILURE;
    }
    std::printf("%s\n", failures == 0U ? "callback failures: ok" : "callback failures: FAILED");
    const int status = failures == 0U ? EXIT_SUCCESS : EXIT_FAILURE;
    return status;
}

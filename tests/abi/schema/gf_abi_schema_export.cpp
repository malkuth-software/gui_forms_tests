// The stage C3 gate: the control schema read through the C ABI alone, written
// in the format of manifests/control-tables.schema.json, equals that file byte for
// byte (carriage returns aside). The program consumes gf_abi.h and the
// standard library only, as a binding generator would.
//
// Usage: gf_abi_schema_export <control-tables.schema.json> <interaction_fields.json>
//        <composites directory> [<written.json>]
// The committed schema spells interaction payloads in C++; the ABI publishes
// them in its own words (K2), so each committed payload is first replaced by
// its entry in manifests/abi/interaction_fields.json (the public map).
// Its composites are the ones the Gallery shows, in the order it first shows
// them: the program loads the same documents through the custom controls
// table, from the composites directory (demo/composites: card-with-action,
// toggle-pill) and its sibling demo/bridge/controls (the bridge panels'
// composites), and lists them through the schema table's composite slots
// (provisional 1.5). The fourth path, when given, receives the schema
// as the ABI gave it, so a failure can be compared line by line.

#include "gui_forms/c/gf_abi.h"

#include <array>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

// The tables this program reads.
struct AbiTables final {
    gf_schema_table schema{};
    gf_custom_controls_table custom_controls{};
};

AbiTables tables;

void require_ok(gf_status status, const char* call) {
    if (status != GF_STATUS_OK) {
        throw std::runtime_error(std::string(call) + " failed with status " + std::to_string(status));
    }
}

std::string_view text_of(gf_utf8_view view) {
    const std::string_view text(view.data, static_cast<std::size_t>(view.size));
    return text;
}

// Appends text as a JSON string literal.
void append_json_string(std::string& out, std::string_view text) {
    out += '"';
    for (std::size_t index = 0; index < text.size(); ++index) {
        const char character = text[index];
        if (character == '"' || character == '\\') {
            out += '\\';
            out += character;
        } else if (character == '\n') {
            out += "\\n";
        } else if (static_cast<unsigned char>(character) < 0x20U) {
            constexpr std::string_view hex = "0123456789abcdef";
            const unsigned int code = static_cast<unsigned char>(character);
            out += "\\u00";
            out += hex[code >> 4U];
            out += hex[code & 0xFU];
        } else {
            out += character;
        }
    }
    out += '"';
}

void append_key(std::string& out, std::string_view indent, std::string_view key) {
    out += indent;
    append_json_string(out, key);
    out += ": ";
}

void append_bool(std::string& out, bool value) {
    out += value ? "true" : "false";
}

// A number in its shortest round-trip form.
void append_number(std::string& out, double value) {
    std::array<char, 32> text{};
    const std::to_chars_result written = std::to_chars(text.data(), text.data() + text.size(), value);
    out.append(text.data(), static_cast<std::size_t>(written.ptr - text.data()));
}

void append_unsigned(std::string& out, std::uint64_t value) {
    out += std::to_string(value);
}

void append_version(std::string& out, std::uint32_t major, std::uint32_t minor) {
    const std::string text = std::to_string(major) + "." + std::to_string(minor);
    append_json_string(out, text);
}

// A colour packed as 0xRRGGBBAA, written #rrggbbaa.
void append_colour(std::string& out, std::uint32_t packed) {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string text = "#";
    for (int shift = 28; shift >= 0; shift -= 4) {
        text += digits[(packed >> static_cast<unsigned int>(shift)) & 0xFU];
    }
    append_json_string(out, text);
}

std::string_view value_kind_name(gf_value_kind kind) {
    switch (kind) {
    case GF_VALUE_KIND_NULL: return "null";
    case GF_VALUE_KIND_BOOLEAN: return "boolean";
    case GF_VALUE_KIND_SIGNED: return "signed_integer";
    case GF_VALUE_KIND_UNSIGNED: return "unsigned_integer";
    case GF_VALUE_KIND_NUMBER: return "number";
    case GF_VALUE_KIND_TEXT: return "text";
    case GF_VALUE_KIND_POINT: return "point";
    case GF_VALUE_KIND_SIZE: return "size";
    case GF_VALUE_KIND_RECTANGLE: return "rectangle";
    case GF_VALUE_KIND_INSETS: return "insets";
    case GF_VALUE_KIND_COLOR: return "color";
    case GF_VALUE_KIND_FONT: return "font";
    case GF_VALUE_KIND_IMAGE: return "image";
    case GF_VALUE_KIND_ENUMERATION: return "enumeration";
    case GF_VALUE_KIND_OBJECT: return "object";
    case GF_VALUE_KIND_COLLECTION: return "collection";
    default: return "unknown";
    }
}

std::string_view serialization_name(gf_schema_serialization serialization) {
    switch (serialization) {
    case GF_SCHEMA_SERIALIZATION_HIDDEN: return "hidden";
    case GF_SCHEMA_SERIALIZATION_VISIBLE: return "visible";
    case GF_SCHEMA_SERIALIZATION_CONTENT: return "content";
    default: return "unknown";
    }
}

// One vocabulary list on one line.
void append_vocabulary_list(std::string& out, gf_schema_vocabulary vocabulary) {
    std::uint64_t count = 0U;
    require_ok(tables.schema.vocabulary_count(vocabulary, &count), "vocabulary_count");
    out += '[';
    for (std::uint64_t index = 0; index < count; ++index) {
        gf_utf8_view name{};
        require_ok(tables.schema.vocabulary_at(vocabulary, index, &name), "vocabulary_at");
        if (index > 0U) out += ", ";
        append_json_string(out, text_of(name));
    }
    out += ']';
}

struct VocabularyKey final {
    std::string_view key;
    gf_schema_vocabulary vocabulary = 0U;
};

void append_vocabulary(std::string& out) {
    constexpr std::array<VocabularyKey, 11> keys{{
        {"part_roles", GF_SCHEMA_VOCABULARY_PART_ROLES},
        {"states", GF_SCHEMA_VOCABULARY_STATES},
        {"custom_states", GF_SCHEMA_VOCABULARY_CUSTOM_STATES},
        {"marks", GF_SCHEMA_VOCABULARY_MARKS},
        {"engine_inputs", GF_SCHEMA_VOCABULARY_ENGINE_INPUTS},
        {"values", GF_SCHEMA_VOCABULARY_VALUES},
        {"families", GF_SCHEMA_VOCABULARY_FAMILIES},
        {"semantic_roles", GF_SCHEMA_VOCABULARY_SEMANTIC_ROLES},
        {"semantic_actions", GF_SCHEMA_VOCABULARY_SEMANTIC_ACTIONS},
        {"semantic_states", GF_SCHEMA_VOCABULARY_SEMANTIC_STATES},
        {"semantic_fields", GF_SCHEMA_VOCABULARY_SEMANTIC_FIELDS},
    }};
    out += "  \"vocabulary\": {\n";
    for (std::size_t index = 0; index < keys.size(); ++index) {
        append_key(out, "    ", keys[index].key);
        append_vocabulary_list(out, keys[index].vocabulary);
        out += index + 1U < keys.size() ? ",\n" : "\n";
    }
    out += "  },\n";
}

void append_primitive_list(std::string& out, std::uint64_t primitive, gf_schema_primitive_list list,
                           std::uint64_t count) {
    out += '[';
    for (std::uint64_t index = 0; index < count; ++index) {
        gf_utf8_view name{};
        require_ok(tables.schema.primitive_name_at(primitive, list, index, &name), "primitive_name_at");
        if (index > 0U) out += ", ";
        append_json_string(out, text_of(name));
    }
    out += ']';
}

void append_parameters(std::string& out, std::uint64_t primitive, std::uint64_t count) {
    out += '[';
    for (std::uint64_t index = 0; index < count; ++index) {
        gf_schema_parameter parameter{};
        parameter.struct_size = sizeof(parameter);
        require_ok(tables.schema.parameter_at(primitive, index, &parameter), "parameter_at");
        out += index == 0U ? "\n" : ",\n";
        out += "          {\"name\": ";
        append_json_string(out, text_of(parameter.name));
        out += ", \"kind\": ";
        if (parameter.kind == GF_SCHEMA_PARAMETER_KIND_NUMBER) {
            out += "\"number\", \"minimum\": ";
            append_number(out, parameter.minimum);
            out += ", \"maximum\": ";
            append_number(out, parameter.maximum);
            out += ", \"default\": ";
            append_number(out, parameter.default_number);
        } else if (parameter.kind == GF_SCHEMA_PARAMETER_KIND_CHOICE) {
            out += "\"choice\", \"choices\": [";
            for (std::uint64_t choice = 0; choice < parameter.choice_count; ++choice) {
                gf_utf8_view name{};
                require_ok(tables.schema.parameter_choice_at(primitive, index, choice, &name), "parameter_choice_at");
                if (choice > 0U) out += ", ";
                append_json_string(out, text_of(name));
            }
            out += "], \"default\": ";
            gf_utf8_view chosen{};
            const std::uint64_t default_choice = static_cast<std::uint64_t>(parameter.default_number);
            require_ok(tables.schema.parameter_choice_at(primitive, index, default_choice, &chosen), "parameter_choice_at");
            append_json_string(out, text_of(chosen));
        } else {
            out += "\"colour\", \"default\": ";
            append_colour(out, parameter.default_color);
        }
        out += ", \"animated\": ";
        append_bool(out, parameter.animated == 1U);
        out += '}';
    }
    out += count == 0U ? "]" : "\n        ]";
}

// The names manifests/control-schema.json spells the effect constants with.
std::string_view effect_time_model_name(gf_schema_effect_time_model model) {
    if (model == GF_SCHEMA_EFFECT_TIME_MODEL_STATIC_POSE) return "static_pose";
    if (model == GF_SCHEMA_EFFECT_TIME_MODEL_TRANSITION) return "transition";
    if (model == GF_SCHEMA_EFFECT_TIME_MODEL_AMBIENT) return "ambient";
    throw std::runtime_error("effect_at reported an unknown time model " + std::to_string(model));
}

std::string_view effect_input_name(gf_schema_effect_input input) {
    if (input == GF_SCHEMA_EFFECT_INPUT_NONE) return "none";
    if (input == GF_SCHEMA_EFFECT_INPUT_POINTER) return "pointer";
    if (input == GF_SCHEMA_EFFECT_INPUT_POINTER_AND_KEYS) return "pointer_and_keys";
    throw std::runtime_error("effect_at reported an unknown input " + std::to_string(input));
}

// engine.effects: the effect programs, one per line in registration order
// (effect_count and effect_at, since 1.1). The manifest leaves out whether
// the plugin verified each, since that depends on the build.
void append_effects(std::string& out) {
    std::uint64_t count = 0;
    require_ok(tables.schema.effect_count(&count), "effect_count");
    append_key(out, "    ", "effects");
    out += '[';
    for (std::uint64_t index = 0; index < count; ++index) {
        gf_schema_effect effect{};
        effect.struct_size = sizeof(effect);
        require_ok(tables.schema.effect_at(index, &effect), "effect_at");
        const bool setup_on_geometry = (effect.flags & GF_SCHEMA_EFFECT_FLAGS_SETUP_ON_GEOMETRY) != 0U;
        out += index == 0U ? "\n      {" : ",\n      {";
        out += "\"name\": ";
        append_json_string(out, text_of(effect.name));
        out += ", \"parent\": ";
        append_json_string(out, text_of(effect.parent));
        out += ", \"time_model\": ";
        append_json_string(out, effect_time_model_name(effect.time_model));
        out += ", \"engine_version\": ";
        append_unsigned(out, effect.engine_version);
        out += ", \"cost\": {\"fixed\": ";
        append_unsigned(out, effect.cost_fixed);
        out += ", \"per_device_pixel\": ";
        append_unsigned(out, effect.cost_per_device_pixel);
        out += "}, \"setup_cost\": ";
        append_unsigned(out, effect.setup_cost);
        out += ", \"setup_on_geometry\": ";
        append_bool(out, setup_on_geometry);
        out += ", \"state_budget\": ";
        append_unsigned(out, effect.state_budget);
        out += ", \"frames_per_second\": ";
        append_number(out, effect.frames_per_second);
        out += ", \"outsets\": [";
        append_number(out, effect.outsets.left);
        out += ", ";
        append_number(out, effect.outsets.top);
        out += ", ";
        append_number(out, effect.outsets.right);
        out += ", ";
        append_number(out, effect.outsets.bottom);
        out += "], \"input\": ";
        append_json_string(out, effect_input_name(effect.input));
        out += '}';
    }
    out += count == 0U ? "]" : "\n    ]";
}

void append_engine(std::string& out) {
    gf_schema_engine engine{};
    engine.struct_size = sizeof(engine);
    require_ok(tables.schema.engine(&engine), "engine");
    out += "  \"engine\": {\n";
    append_key(out, "    ", "version");
    append_version(out, engine.version_major, engine.version_minor);
    out += ",\n";
    append_key(out, "    ", "cascade_levels");
    append_vocabulary_list(out, GF_SCHEMA_VOCABULARY_CASCADE_LEVELS);
    out += ",\n";
    append_key(out, "    ", "budgets");
    out += "{\"operations_per_device_pixel\": ";
    append_unsigned(out, engine.operations_per_device_pixel);
    out += ", \"animated_operations_per_frame\": ";
    append_unsigned(out, engine.animated_operations_per_frame);
    out += "},\n";
    append_key(out, "    ", "primitives");
    out += '[';
    for (std::uint64_t index = 0; index < engine.primitive_count; ++index) {
        gf_schema_primitive primitive{};
        primitive.struct_size = sizeof(primitive);
        require_ok(tables.schema.primitive_at(index, &primitive), "primitive_at");
        out += index == 0U ? "\n" : ",\n";
        out += "      {\n";
        append_key(out, "        ", "name");
        append_json_string(out, text_of(primitive.name));
        out += ",\n";
        append_key(out, "        ", "introduced");
        append_version(out, primitive.introduced_major, primitive.introduced_minor);
        out += ",\n";
        append_key(out, "        ", "roles");
        append_primitive_list(out, index, GF_SCHEMA_PRIMITIVE_LIST_ROLES, primitive.role_count);
        out += ",\n";
        append_key(out, "        ", "states_read");
        append_primitive_list(out, index, GF_SCHEMA_PRIMITIVE_LIST_STATES_READ, primitive.state_read_count);
        out += ",\n";
        append_key(out, "        ", "inputs_read");
        append_primitive_list(out, index, GF_SCHEMA_PRIMITIVE_LIST_INPUTS_READ, primitive.input_read_count);
        out += ",\n";
        append_key(out, "        ", "cost");
        out += "{\"per_device_pixel\": ";
        append_unsigned(out, primitive.cost_per_device_pixel);
        out += ", \"fixed\": ";
        append_unsigned(out, primitive.cost_fixed);
        out += ", \"preparation_per_device_pixel\": ";
        append_unsigned(out, primitive.cost_preparation_per_device_pixel);
        out += "},\n";
        append_key(out, "        ", "outsets");
        out += '[';
        append_number(out, primitive.outsets.left);
        out += ", ";
        append_number(out, primitive.outsets.top);
        out += ", ";
        append_number(out, primitive.outsets.right);
        out += ", ";
        append_number(out, primitive.outsets.bottom);
        out += "],\n";
        append_key(out, "        ", "parameters");
        append_parameters(out, index, primitive.parameter_count);
        out += "\n      }";
    }
    out += engine.primitive_count == 0U ? "]" : "\n    ]";
    out += ",\n";
    append_key(out, "    ", "expressions");
    out += "{\"maximum_operations\": ";
    append_unsigned(out, engine.expression_maximum_operations);
    out += ", \"maximum_stack\": ";
    append_unsigned(out, engine.expression_maximum_stack);
    out += ", \"operations\": ";
    append_vocabulary_list(out, GF_SCHEMA_VOCABULARY_EXPRESSION_OPERATIONS);
    out += "},\n";
    append_key(out, "    ", "published_values");
    out += "{\"maximum\": ";
    append_unsigned(out, engine.published_values_maximum);
    out += "},\n";
    append_key(out, "    ", "transitions");
    out += "{\"engine_properties\": ";
    append_vocabulary_list(out, GF_SCHEMA_VOCABULARY_ENGINE_PROPERTIES);
    out += ", \"maximum_states\": ";
    append_unsigned(out, engine.transition_maximum_states);
    out += ", \"maximum_per_part\": ";
    append_unsigned(out, engine.transition_maximum_per_part);
    out += "},\n";
    append_key(out, "    ", "ambient");
    out += "{\"maximum_frames_per_second\": ";
    append_number(out, engine.ambient_maximum_frames_per_second);
    out += ", \"maximum_window_fraction\": ";
    append_number(out, engine.ambient_maximum_window_fraction);
    out += "},\n";
    append_effects(out);
    out += "\n  },\n";
}

// The states of a type, an item system or a part (see tables.schema.state_at).
void append_states(std::string& out, std::uint64_t type, std::uint64_t system, std::uint64_t part,
                   std::uint64_t count) {
    out += '[';
    for (std::uint64_t index = 0; index < count; ++index) {
        gf_utf8_view name{};
        require_ok(tables.schema.state_at(type, system, part, index, &name), "state_at");
        if (index > 0U) out += ", ";
        append_json_string(out, text_of(name));
    }
    out += ']';
}

void append_custom_states(std::string& out, std::uint64_t type, std::uint64_t system, std::uint64_t count) {
    out += '[';
    for (std::uint64_t index = 0; index < count; ++index) {
        gf_utf8_view name{};
        require_ok(tables.schema.custom_state_at(type, system, index, &name), "custom_state_at");
        if (index > 0U) out += ", ";
        append_json_string(out, text_of(name));
    }
    out += ']';
}

void append_parts(std::string& out, std::string_view indent, std::uint64_t type, std::uint64_t system,
                  std::uint64_t count) {
    out += "[\n";
    for (std::uint64_t index = 0; index < count; ++index) {
        gf_schema_part part{};
        part.struct_size = sizeof(part);
        require_ok(tables.schema.part_at(type, system, index, &part), "part_at");
        out += indent;
        out += "  {\"name\": ";
        append_json_string(out, text_of(part.name));
        out += ", \"role\": ";
        append_json_string(out, text_of(part.role));
        out += ", \"composed_from\": ";
        if (part.composed_from.size == 0U) {
            out += "null";
        } else {
            append_json_string(out, text_of(part.composed_from));
        }
        out += ", \"states\": ";
        append_states(out, type, system, index, part.state_count);
        out += index + 1U < count ? "},\n" : "}\n";
    }
    out += indent;
    out += ']';
}

void append_item_systems(std::string& out, std::uint64_t type, std::uint64_t count) {
    out += '[';
    for (std::uint64_t index = 0; index < count; ++index) {
        gf_schema_item_system system{};
        system.struct_size = sizeof(system);
        require_ok(tables.schema.item_system_at(type, index, &system), "item_system_at");
        out += index == 0U ? "\n" : ",\n";
        out += "        {\n";
        append_key(out, "          ", "name");
        append_json_string(out, text_of(system.name));
        out += ",\n";
        append_key(out, "          ", "parts");
        append_parts(out, "          ", type, index, system.part_count);
        out += ",\n";
        append_key(out, "          ", "states");
        append_states(out, type, index, GF_SCHEMA_NONE, system.state_count);
        out += ",\n";
        append_key(out, "          ", "custom_states");
        append_custom_states(out, type, index, system.custom_state_count);
        out += "\n        }";
    }
    out += count == 0U ? "]" : "\n      ]";
}

// Which property list append_properties writes: a type's own
// (property_at, choice_at), the ones it provides to its children
// (child_property_at, child_choice_at, since 1.1), or a loaded composite's
// declared ones (composite_property_at, composite_choice_at, provisional
// 1.5; type is then the composite's identity).
enum class PropertyList : std::uint8_t { own, provided_to_children, composite_declared };

void append_properties(std::string& out, std::uint64_t type, std::uint64_t count, PropertyList list) {
    decltype(gf_schema_table::property_at) read_property = tables.schema.property_at;
    decltype(gf_schema_table::choice_at) read_choice = tables.schema.choice_at;
    if (list == PropertyList::provided_to_children) {
        read_property = tables.schema.child_property_at;
        read_choice = tables.schema.child_choice_at;
    } else if (list == PropertyList::composite_declared) {
        read_property = tables.schema.composite_property_at;
        read_choice = tables.schema.composite_choice_at;
    }
    out += '[';
    for (std::uint64_t index = 0; index < count; ++index) {
        gf_schema_property property{};
        property.struct_size = sizeof(property);
        require_ok(read_property(type, index, &property), "property_at");
        out += index == 0U ? "\n" : ",\n";
        out += "        {\"name\": ";
        append_json_string(out, text_of(property.name));
        out += ", \"kind\": ";
        append_json_string(out, value_kind_name(property.kind));
        out += ", \"category\": ";
        append_json_string(out, text_of(property.category));
        out += ", \"enumeration\": ";
        if (property.enumeration.size == 0U) {
            out += "null";
        } else {
            append_json_string(out, text_of(property.enumeration));
        }
        out += ", \"choices\": [";
        for (std::uint64_t choice = 0; choice < property.choice_count; ++choice) {
            gf_schema_choice value{};
            value.struct_size = sizeof(value);
            require_ok(read_choice(type, index, choice, &value), "choice_at");
            if (choice > 0U) out += ", ";
            append_json_string(out, text_of(value.name));
        }
        out += "]";
        out += ", \"readable\": ";
        append_bool(out, (property.flags & GF_SCHEMA_PROPERTY_FLAGS_READABLE) != 0U);
        out += ", \"writable\": ";
        append_bool(out, (property.flags & GF_SCHEMA_PROPERTY_FLAGS_WRITABLE) != 0U);
        out += ", \"bindable\": ";
        append_bool(out, (property.flags & GF_SCHEMA_PROPERTY_FLAGS_BINDABLE) != 0U);
        out += ", \"nullable\": ";
        append_bool(out, (property.flags & GF_SCHEMA_PROPERTY_FLAGS_NULLABLE) != 0U);
        out += ", \"serialization\": ";
        append_json_string(out, serialization_name(property.serialization));
        out += "}";
    }
    out += count == 0U ? "]" : "\n      ]";
}

void append_interactions(std::string& out, std::uint64_t type, std::uint64_t count) {
    out += '[';
    for (std::uint64_t index = 0; index < count; ++index) {
        gf_schema_interaction interaction{};
        interaction.struct_size = sizeof(interaction);
        require_ok(tables.schema.interaction_at(type, index, &interaction), "interaction_at");
        out += index == 0U ? "\n" : ",\n";
        out += "        {\"name\": ";
        append_json_string(out, text_of(interaction.name));
        out += ", \"payload\": ";
        append_json_string(out, text_of(interaction.payload));
        out += ", \"mutable_payload\": ";
        append_bool(out, interaction.mutable_payload == 1U);
        out += "}";
    }
    out += count == 0U ? "]" : "\n      ]";
}

std::string_view kind_name(gf_schema_kind kind) {
    switch (kind) {
    case GF_SCHEMA_KIND_CONTROL: return "control";
    case GF_SCHEMA_KIND_COMPONENT: return "component";
    case GF_SCHEMA_KIND_SERVICE: return "service";
    case GF_SCHEMA_KIND_DEFINED_CONTROL: return "defined_control";
    default: return "unknown";
    }
}

// A loaded composite's states, or (part not GF_SCHEMA_NONE) one part's.
void append_composite_states(std::string& out, std::uint64_t composite, std::uint64_t part, std::uint64_t count) {
    out += '[';
    for (std::uint64_t index = 0; index < count; ++index) {
        gf_utf8_view name{};
        require_ok(tables.schema.composite_state_at(composite, part, index, &name), "composite_state_at");
        if (index > 0U) out += ", ";
        append_json_string(out, text_of(name));
    }
    out += ']';
}

void append_composite_custom_states(std::string& out, std::uint64_t composite, std::uint64_t count) {
    out += '[';
    for (std::uint64_t index = 0; index < count; ++index) {
        gf_utf8_view name{};
        require_ok(tables.schema.composite_custom_state_at(composite, index, &name), "composite_custom_state_at");
        if (index > 0U) out += ", ";
        append_json_string(out, text_of(name));
    }
    out += ']';
}

// As append_parts writes a type's, one part per line.
void append_composite_parts(std::string& out, std::uint64_t composite, std::uint64_t count) {
    out += "[\n";
    for (std::uint64_t index = 0; index < count; ++index) {
        gf_schema_part part{};
        part.struct_size = sizeof(part);
        require_ok(tables.schema.composite_part_at(composite, index, &part), "composite_part_at");
        out += "        {\"name\": ";
        append_json_string(out, text_of(part.name));
        out += ", \"role\": ";
        append_json_string(out, text_of(part.role));
        out += ", \"composed_from\": ";
        if (part.composed_from.size == 0U) {
            out += "null";
        } else {
            append_json_string(out, text_of(part.composed_from));
        }
        out += ", \"states\": ";
        append_composite_states(out, composite, index, part.state_count);
        out += index + 1U < count ? "},\n" : "}\n";
    }
    out += "      ]";
}

// One loaded composite as the gallery's writer lists it: anatomy, declared
// properties, events (payload in the ABI's words, null for none), commands
// and slot.
void append_composite(std::string& out, const gf_schema_composite& record) {
    const std::uint64_t composite = record.composite;
    out += "    {\n";
    append_key(out, "      ", "id");
    append_json_string(out, text_of(record.id));
    out += ",\n";
    append_key(out, "      ", "name");
    append_json_string(out, text_of(record.name));
    out += ",\n";
    append_key(out, "      ", "version");
    append_json_string(out, text_of(record.version));
    out += ",\n";
    append_key(out, "      ", "kind");
    append_json_string(out, "composite");
    out += ",\n";
    append_key(out, "      ", "slot");
    if (record.slot.size == 0U) {
        out += "null";
    } else {
        append_json_string(out, text_of(record.slot));
    }
    out += ",\n";
    append_key(out, "      ", "parts");
    append_composite_parts(out, composite, record.part_count);
    out += ",\n";
    append_key(out, "      ", "states");
    append_composite_states(out, composite, GF_SCHEMA_NONE, record.state_count);
    out += ",\n";
    append_key(out, "      ", "custom_states");
    append_composite_custom_states(out, composite, record.custom_state_count);
    out += ",\n";
    append_key(out, "      ", "properties");
    append_properties(out, composite, record.property_count, PropertyList::composite_declared);
    out += ",\n";
    append_key(out, "      ", "events");
    out += '[';
    for (std::uint64_t index = 0; index < record.event_count; ++index) {
        gf_schema_interaction event{};
        event.struct_size = sizeof(event);
        require_ok(tables.schema.composite_event_at(composite, index, &event), "composite_event_at");
        if (index > 0U) out += ", ";
        out += "{\"name\": ";
        append_json_string(out, text_of(event.name));
        out += ", \"payload\": ";
        if (event.payload.size == 0U) {
            out += "null";
        } else {
            append_json_string(out, text_of(event.payload));
        }
        out += '}';
    }
    out += "],\n";
    append_key(out, "      ", "commands");
    out += '[';
    for (std::uint64_t index = 0; index < record.command_count; ++index) {
        gf_utf8_view name{};
        require_ok(tables.schema.composite_command_at(composite, index, &name), "composite_command_at");
        if (index > 0U) out += ", ";
        append_json_string(out, text_of(name));
    }
    out += "]\n    }";
}

std::string render_schema() {
    std::string out;
    out += "{\n";
    out += "  \"schema\": 2,\n";
    out += "  \"notes\": [\n";
    out += "    \"Generated by gui_forms_gallery_pages_tests from the run-time registry "
           "(stage T1): set GUI_FORMS_CONTROL_SCHEMA_WRITE=1 and run that test to rewrite it. "
           "Do not edit.\",\n";
    out += "    \"Controls list their parts, states, item systems, properties and interactions; "
           "components list their interactions. Every name is stored in snake_case; CSS-family "
           "documents write it in kebab-case and displays in PascalCase.\",\n";
    out += "    \"Composites list the composite controls the Gallery shows (.control documents): their "
           "anatomy, declared properties, events with payload kinds, commands and slot; their name, "
           "events and commands are as the document writes them.\"\n";
    out += "  ],\n";
    append_vocabulary(out);
    append_engine(out);
    std::uint64_t type_count = 0U;
    require_ok(tables.schema.type_count(&type_count), "type_count");
    out += "  \"types\": [";
    for (std::uint64_t index = 0; index < type_count; ++index) {
        gf_schema_type type{};
        type.struct_size = sizeof(type);
        require_ok(tables.schema.type_at(index, &type), "type_at");
        out += index == 0U ? "\n" : ",\n";
        out += "    {\n";
        append_key(out, "      ", "id");
        append_json_string(out, text_of(type.id));
        out += ",\n";
        append_key(out, "      ", "type");
        append_json_string(out, text_of(type.type_name));
        out += ",\n";
        append_key(out, "      ", "kind");
        append_json_string(out, kind_name(type.kind));
        if (type.kind == GF_SCHEMA_KIND_CONTROL) {
            out += ",\n";
            append_key(out, "      ", "parts");
            append_parts(out, "      ", index, GF_SCHEMA_NONE, type.part_count);
            out += ",\n";
            append_key(out, "      ", "states");
            append_states(out, index, GF_SCHEMA_NONE, GF_SCHEMA_NONE, type.state_count);
            out += ",\n";
            append_key(out, "      ", "custom_states");
            append_custom_states(out, index, GF_SCHEMA_NONE, type.custom_state_count);
            out += ",\n";
            append_key(out, "      ", "item_systems");
            append_item_systems(out, index, type.item_system_count);
            out += ",\n";
            append_key(out, "      ", "properties");
            append_properties(out, index, type.property_count, PropertyList::own);
            // Exported only when there are some, as the C++ export does.
            std::uint64_t child_count = 0U;
            require_ok(tables.schema.child_property_count(index, &child_count), "child_property_count");
            if (child_count != 0U) {
                out += ",\n";
                append_key(out, "      ", "child_properties");
                append_properties(out, index, child_count, PropertyList::provided_to_children);
            }
        }
        out += ",\n";
        append_key(out, "      ", "interactions");
        append_interactions(out, index, type.interaction_count);
        out += "\n    }";
    }
    out += "\n  ],\n";
    std::uint64_t composite_count = 0U;
    require_ok(tables.schema.composite_count(&composite_count), "composite_count");
    out += "  \"composites\": [";
    for (std::uint64_t index = 0; index < composite_count; ++index) {
        gf_schema_composite record{};
        record.struct_size = sizeof(record);
        require_ok(tables.schema.composite_at(index, &record), "composite_at");
        out += index == 0U ? "\n" : ",\n";
        append_composite(out, record);
    }
    out += composite_count == 0U ? "]\n}\n" : "\n  ]\n}\n";
    return out;
}

// The committed file's text without carriage returns.
// The map from a payload's C++ spelling to the ABI's words: one
// `    "spelling": "fields",` line per entry, as abi_event_catalog.py writes
// it (neither side holds a quote or a backslash).
std::map<std::string, std::string, std::less<>> read_payload_fields(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error(std::string("cannot read ") + path);
    }
    std::map<std::string, std::string, std::less<>> fields;
    std::string line;
    while (std::getline(file, line)) {
        const std::size_t first = line.find("    \"");
        const std::size_t separator = line.find("\": \"");
        if (first != 0U || separator == std::string::npos || line.find("\"payloads\"") != std::string::npos) {
            continue;
        }
        const std::size_t value_start = separator + 4U;
        const std::size_t value_end = line.rfind('"');
        if (value_end < value_start) {
            throw std::runtime_error(std::string("malformed entry in ") + path + ": " + line);
        }
        std::string spelling = line.substr(5U, separator - 5U);
        std::string value = line.substr(value_start, value_end - value_start);
        fields.insert_or_assign(std::move(spelling), std::move(value));
    }
    return fields;
}

// The committed schema with every interaction payload in the ABI's words.
std::string translate_payloads(const std::string& committed,
                               const std::map<std::string, std::string, std::less<>>& fields) {
    constexpr std::string_view marker = "\"payload\": \"";
    std::string translated;
    translated.reserve(committed.size());
    std::size_t position = 0U;
    for (;;) {
        const std::size_t found = committed.find(marker, position);
        if (found == std::string::npos) {
            translated.append(committed, position, std::string::npos);
            break;
        }
        const std::size_t start = found + marker.size();
        const std::size_t end = committed.find('"', start);
        if (end == std::string::npos) {
            throw std::runtime_error("an unterminated payload in the committed schema");
        }
        const std::string_view spelling(committed.data() + start, end - start);
        const std::map<std::string, std::string, std::less<>>::const_iterator entry = fields.find(spelling);
        if (entry == fields.end()) {
            throw std::runtime_error("interaction_fields.json has no entry for the payload \"" +
                                     std::string(spelling) + "\"");
        }
        translated.append(committed, position, start - position);
        translated += (*entry).second;
        position = end;
    }
    return translated;
}

std::string read_committed(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error(std::string("cannot read ") + path);
    }
    const std::string raw((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::string text;
    text.reserve(raw.size());
    for (const char character : raw) {
        if (character != '\r') text += character;
    }
    return text;
}

// The first line on which two texts differ, counted from one.
std::size_t first_different_line(std::string_view left, std::string_view right) {
    std::size_t line = 1U;
    const std::size_t shorter = left.size() < right.size() ? left.size() : right.size();
    for (std::size_t index = 0; index < shorter; ++index) {
        if (left[index] != right[index]) return line;
        if (left[index] == '\n') ++line;
    }
    return line;
}

// The demo composites the Gallery shows, in the order it first shows them
// (the committed schema's order), relative to the composites directory, and
// the child types their documents name.
constexpr std::array<std::string_view, 18> composite_files{
    "card-with-action.control",
    "toggle-pill.control",
    "../bridge/controls/bridge-alert-row.control",
    "../bridge/controls/bridge-bar-gauge.control",
    "../bridge/controls/bridge-switch-unit.control",
    "../bridge/controls/bridge-radial-gauge.control",
    "../bridge/controls/bridge-command-lever.control",
    "../bridge/controls/bridge-top-bar.control",
    "../bridge/controls/bridge-alert-button.control",
    "../bridge/controls/bridge-mode-key.control",
    "../bridge/controls/bridge-readout.control",
    "../bridge/controls/bridge-frequency.control",
    "../bridge/controls/bridge-brilliance.control",
    "../bridge/controls/bridge-setpoint-readout.control",
    "../bridge/controls/bridge-rate-of-turn.control",
    "../bridge/controls/bridge-rudder.control",
    "../bridge/controls/bridge-heading.control",
    "../bridge/controls/bridge-attitude.control"};
constexpr std::array<std::string_view, 10> composite_child_types{
    "flex_panel", "label", "button", "badge", "indicator_lamp", "linear_gauge", "track_bar",
    "seven_segment_display", "radial_gauge", "toggle_switch"};

// Loads every composite_files document from directory through the custom
// controls table, in order, into definitions; the caller releases them
// after rendering (the listing lasts while they are held).
void load_composites(const char* directory, std::vector<gf_object>& definitions) {
    std::array<gf_utf8_view, composite_child_types.size()> types{};
    for (std::size_t index = 0; index < composite_child_types.size(); ++index) {
        types[index] = gf_utf8_view{composite_child_types[index].data(), composite_child_types[index].size()};
    }
    definitions.reserve(composite_files.size());
    for (const std::string_view relative : composite_files) {
        std::string path(directory);
        path += '/';
        path += relative;
        // The document's own file name, as the Gallery's loader names it.
        const std::size_t slash = relative.rfind('/');
        const std::string_view file_name = slash == std::string_view::npos ? relative : relative.substr(slash + 1U);
        const std::string document = read_committed(path.c_str());
        gf_composite_spec spec{};
        spec.struct_size = sizeof(spec);
        spec.file = gf_utf8_view{file_name.data(), file_name.size()};
        spec.document = gf_utf8_view{document.data(), document.size()};
        spec.child_types = types.data();
        spec.child_type_count = types.size();
        gf_object definition = 0U;
        const gf_status loaded = tables.custom_controls.load_composite(&spec, &definition);
        if (loaded != GF_STATUS_OK) {
            throw std::runtime_error("load_composite refused " + path + " with status " + std::to_string(loaded));
        }
        definitions.push_back(definition);
    }
}

int run(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "usage: gf_abi_schema_export <control-tables.schema.json> <interaction_fields.json> "
                     "<composites directory> [<written.json>]\n";
        return 2;
    }
    tables.schema.struct_size = sizeof(tables.schema);
    require_ok(gf_abi_get_table(GF_TABLE_SCHEMA, GF_ABI_MAJOR, GF_ABI_MINOR, &tables.schema, sizeof(tables.schema)),
               "gf_abi_get_table");
    tables.custom_controls.struct_size = sizeof(tables.custom_controls);
    require_ok(gf_abi_get_table(GF_TABLE_CUSTOM_CONTROLS, GF_ABI_MAJOR, GF_ABI_MINOR, &tables.custom_controls,
                                sizeof(tables.custom_controls)),
               "gf_abi_get_table");
    gf_objects_table objects{};
    objects.struct_size = sizeof(objects);
    require_ok(gf_abi_get_table(GF_TABLE_OBJECTS, GF_ABI_MAJOR, GF_ABI_MINOR, &objects, sizeof(objects)),
               "gf_abi_get_table");
    std::vector<gf_object> definitions;
    load_composites(argv[3], definitions);
    const std::string written = render_schema();
    for (const gf_object definition : definitions) {
        require_ok(objects.release(definition), "objects.release");
    }
    if (argc > 4) {
        std::ofstream file(argv[4], std::ios::binary | std::ios::trunc);
        file << written;
    }
    const std::map<std::string, std::string, std::less<>> fields = read_payload_fields(argv[2]);
    const std::string committed = translate_payloads(read_committed(argv[1]), fields);
    std::uint64_t type_count = 0U;
    require_ok(tables.schema.type_count(&type_count), "type_count");
    if (committed != written) {
        std::cerr << "the schema read through the C ABI differs from " << argv[1] << " from line "
                  << first_different_line(committed, written) << "\n";
        return 1;
    }
    std::cout << "C ABI schema: " << type_count << " types, " << written.size()
              << " bytes, equal to the committed control schema\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "gf_abi_schema_export: " << error.what() << "\n";
        return 1;
    }
}

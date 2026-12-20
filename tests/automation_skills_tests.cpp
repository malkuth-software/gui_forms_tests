// The MCP skills GUI.Forms generates (src/controls/automation/skills,
// SEP-2640). The class of fault hunted: a skill that drifts from what it is
// derived from, or whose bytes change with nothing changed. Checked:
// - the same inputs give the same bytes, and a change of input changes
//   only what derives from it;
// - completeness against the sources: every registry family has its file
//   and every registry type is in its family's file and no other; every
//   built-in tool is in the interface skill and none of the program's;
//   every program tool and command is in the program's skill; one task
//   file per help topic, with each referenced stable ID resolved;
// - the program's prefix comes from its identity, a registered skill is
//   served under it, and one named as the program's own is not;
// - every path is one stxlib::mcp's bind_skill accepts (unreserved
//   segments, no "." or "..", no duplicates, no SKILL.md).

#include "src/controls/automation/skills/model_skills.hpp"
#include "src/controls/form_catalog/form_catalog.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

using namespace gui_forms;
using namespace gui_forms::automation;

namespace {

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "automation skills test failed: " << message << '\n';
    std::exit(1);
}

bool has(const std::string& text, std::string_view piece) {
    return text.find(piece) != std::string::npos;
}

ToolSpec tool(std::string name, std::string description, ToolAccess access) {
    ToolSpec spec{};
    spec.name = std::move(name);
    spec.title = spec.name;
    spec.description = std::move(description);
    spec.input_schema = "{\"type\":\"object\",\"properties\":{}}";
    spec.access = access;
    return spec;
}

SkillInputs sample_inputs() {
    SkillInputs inputs{};
    inputs.tools.push_back(tool("windows", "Lists every window. A read.", ToolAccess::read_only));
    inputs.tools.push_back(tool("snapshot", "The control tree as an outline. A read.", ToolAccess::read_only));
    inputs.tools.push_back(tool("act", "A semantic action on a node.", ToolAccess::acting));
    inputs.tools.push_back(tool("paint_draw", "Draws a shape, one undo step.", ToolAccess::acting));
    inputs.tools.push_back(tool("command_file-save", "The program's command \"Save\".", ToolAccess::acting));
    InspectSectionEntry section{};
    section.name = "summary";
    section.description = "the window in one paragraph";
    inputs.sections.push_back(section);
    SkillCommand save{};
    save.stable_id = "file-save";
    save.tool = "command_file-save";
    save.title = "Save";
    save.shortcut = "Ctrl+S";
    save.opens_dialog = true;
    SkillCommand clear{};
    clear.stable_id = "image-clear";
    clear.tool = "command_image-clear";
    clear.title = "Clear image";
    clear.destructive = true;
    inputs.commands.push_back(save);
    inputs.commands.push_back(clear);
    SkillTopic topic{};
    topic.stable_id = "help.first-picture";
    topic.title = "Make your first picture";
    topic.body = "Click [Pencil](home.pencil), then [Save](file-save). See [the site](https://example.com).";
    inputs.topics.push_back(topic);
    inputs.identity = "app.example.plan-paint";
    inputs.product = "Plan Paint";
    inputs.note = "Shapes float until committed.";
    return inputs;
}

const StaticSkill* skill_at(const std::vector<StaticSkill>& skills, std::string_view path) {
    for (const StaticSkill& skill : skills) {
        if (skill.path == path) return &skill;
    }
    return nullptr;
}

const SkillFileText* file_at(const StaticSkill& skill, std::string_view path) {
    for (const SkillFileText& file : skill.files) {
        if (file.path == path) return &file;
    }
    return nullptr;
}

bool same_skills(const std::vector<StaticSkill>& left, const std::vector<StaticSkill>& right) {
    if (left.size() != right.size()) return false;
    for (std::size_t index = 0; index < left.size(); ++index) {
        const StaticSkill& a = left[index];
        const StaticSkill& b = right[index];
        if (a.path != b.path || a.name != b.name || a.description != b.description || a.body != b.body) return false;
        if (a.files.size() != b.files.size()) return false;
        for (std::size_t file = 0; file < a.files.size(); ++file) {
            if (a.files[file].path != b.files[file].path || a.files[file].bytes != b.files[file].bytes) return false;
        }
    }
    return true;
}

bool unreserved_path(std::string_view path) {
    if (path.empty() || path.front() == '/' || path.back() == '/') return false;
    std::size_t start = 0;
    while (start <= path.size()) {
        std::size_t end = path.find('/', start);
        if (end == std::string_view::npos) end = path.size();
        const std::string_view segment = path.substr(start, end - start);
        if (segment.empty() || segment == "." || segment == "..") return false;
        for (const char character : segment) {
            const bool letter = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
            const bool digit = character >= '0' && character <= '9';
            if (!letter && !digit && character != '-' && character != '.' && character != '_' && character != '~') {
                return false;
            }
        }
        start = end + 1;
    }
    return true;
}

void same_inputs_same_bytes() {
    std::vector<StaticSkill> first{};
    std::vector<StaticSkill> second{};
    make_model_skills(sample_inputs(), first);
    make_model_skills(sample_inputs(), second);
    require(same_skills(first, second), "the same inputs give the same bytes");
    // A changed note changes the program's SKILL.md only.
    SkillInputs changed = sample_inputs();
    changed.note = "Shapes are committed at once.";
    std::vector<StaticSkill> third{};
    make_model_skills(changed, third);
    require(third.size() == first.size(), "a changed note keeps the skills");
    require(third[0].body == first[0].body, "a changed note leaves the interface skill");
    require(third[1].body != first[1].body, "a changed note changes the program's SKILL.md");
    for (std::size_t file = 0; file < first[1].files.size(); ++file) {
        require(third[1].files[file].bytes == first[1].files[file].bytes, "a changed note leaves the files");
    }
}

void families_are_complete() {
    std::vector<StaticSkill> skills{};
    make_model_skills(sample_inputs(), skills);
    const StaticSkill* const interface = skill_at(skills, "gui-forms/gui-forms-interface");
    require(interface != nullptr, "the interface skill is served");
    require((*interface).name == "gui-forms-interface", "the interface skill's name is its last segment");
    const std::span<const form_catalog::FormCatalogEntry> catalog = form_catalog::registry_catalog();
    require(!catalog.empty(), "the registry has types");
    for (const form_catalog::FormCatalogEntry& entry : catalog) {
        require(!entry.category.empty() && !entry.purpose.empty(), "every registry type has a family and purpose");
        const std::string line = "- `" + std::string(entry.id) + "` (gui_forms::";
        std::size_t holders = 0;
        bool in_own = false;
        for (const SkillFileText& file : (*interface).files) {
            if (file.path.compare(0, 9, "controls/") != 0) continue;
            if (!has(file.bytes, line)) continue;
            ++holders;
            in_own = in_own || has(file.bytes, "# " + std::string(entry.category) + "\n");
        }
        require(holders == 1 && in_own, "every registry type is in its family's file and no other");
    }
    for (const SkillFileText& file : (*interface).files) {
        if (file.path.compare(0, 9, "controls/") != 0) continue;
        require(has((*interface).body, "](" + file.path + ")"), "SKILL.md links every family file");
    }
}

void tools_land_where_they_belong() {
    const SkillInputs inputs = sample_inputs();
    std::vector<StaticSkill> skills{};
    make_model_skills(inputs, skills);
    const StaticSkill& interface = skills[0];
    const StaticSkill* const program = skill_at(skills, "app.example.plan-paint/plan-paint");
    require(program != nullptr, "the program's skill is under its identity, named from it");
    const SkillFileText* const interface_tools = file_at(interface, "tools.md");
    const SkillFileText* const program_tools = file_at(*program, "tools.md");
    const SkillFileText* const commands = file_at(*program, "commands.md");
    const SkillFileText* const inspect = file_at(interface, "inspect.md");
    require(interface_tools && program_tools && commands && inspect, "the skills' files are there");
    for (const char* const built_in : {"windows", "snapshot", "act"}) {
        require(has(interface.body, std::string("`") + built_in + "`"), "SKILL.md lists every built-in tool");
        require(has((*interface_tools).bytes, std::string("## ") + built_in + "\n"), "tools.md has every built-in");
        require(!has((*program_tools).bytes, std::string("## ") + built_in + "\n"), "no built-in in the program's");
    }
    require(has((*program_tools).bytes, "## paint_draw\n"), "the program's tool is in its tools.md");
    require(!has((*interface_tools).bytes, "paint_draw"), "the program's tool is not in the interface skill");
    require(!has((*program_tools).bytes, "## command_file-save"), "commands are not listed as tools");
    require(has((*commands).bytes, "`command_file-save` [file-save] Save (Ctrl+S)"), "a command and its shortcut");
    require(has((*commands).bytes, "opens a dialog"), "a dialog opener is marked");
    require(has((*commands).bytes, "`command_image-clear` [image-clear] Clear image\n  - destructive"),
            "a destructive command is marked");
    require(has((*inspect).bytes, "- `summary`: the window in one paragraph"), "inspect.md lists the sections");
    require(has((*program).body, "Shapes float until committed."), "the note is the program's SKILL.md body");
}

void topics_become_tasks() {
    std::vector<StaticSkill> skills{};
    make_model_skills(sample_inputs(), skills);
    const StaticSkill& program = skills[1];
    const SkillFileText* const task = file_at(program, "tasks/help.first-picture.md");
    require(task != nullptr, "one task file per help topic, named by its stable ID");
    require(has((*task).bytes, "# Make your first picture\n\nClick [Pencil](home.pencil)"), "the topic's prose");
    require(has((*task).bytes, "`command_file-save` [file-save] Save"), "a referenced command is resolved");
    require(has((*task).bytes, "- [home.pencil]: a control"), "a referenced control is named");
    require(!has((*task).bytes, "example.com]"), "a link to anything else is not a reference");
    const std::vector<std::string> references = help_references("[a](x.y) [b](x.y) [c](http://z) [d](Bad)");
    require(references.size() == 1 && references[0] == "x.y", "references: stable IDs, once each");
}

void prefixes_and_registered_skills() {
    require(skill_name_of("app.malkuthsoft.planpaint") == "planpaint", "the name is the identity's last segment");
    require(skill_name_of("app.vendor.My_App") == "my-app", "the name is made lowercase words");
    require(skill_name_of("app.vendor.--") == "", "no name from no letters");
    SkillInputs inputs = sample_inputs();
    RegisteredSkill extra{};
    extra.name = "sprites";
    extra.description = "Sprite sheets";
    extra.body = "Use Atlas.";
    extra.files.push_back(RegisteredSkillFile{"examples/sheet.md", "rows and columns"});
    inputs.registered.push_back(extra);
    RegisteredSkill impostor{};
    impostor.name = "plan-paint";
    impostor.description = "Not the program's own";
    inputs.registered.push_back(impostor);
    std::vector<StaticSkill> skills{};
    make_model_skills(inputs, skills);
    require(skills.size() == 3, "interface, program and one registered skill");
    require(skill_at(skills, "app.example.plan-paint/sprites") != nullptr, "a registered skill is under the prefix");
    for (const StaticSkill& skill : skills) {
        require(skill.path.compare(0, 10, "gui-forms/") != 0 || skill.name == "gui-forms-interface",
                "only the library serves under gui-forms/");
        require(skill.description != "Not the program's own", "a registered skill cannot take the program's path");
    }
}

void paths_bind() {
    std::vector<StaticSkill> skills{};
    make_model_skills(sample_inputs(), skills);
    for (const StaticSkill& skill : skills) {
        require(unreserved_path(skill.path), "a skill path is unreserved segments");
        require(skill.path.size() >= skill.name.size() &&
                    skill.path.compare(skill.path.size() - skill.name.size(), skill.name.size(), skill.name) == 0,
                "a skill path ends with its name");
        for (std::size_t index = 0; index < skill.files.size(); ++index) {
            const std::string& path = skill.files[index].path;
            require(unreserved_path(path) && path != "SKILL.md", "a file path binds");
            for (std::size_t other = 0; other < index; ++other) {
                require(skill.files[other].path != path, "no file path twice");
            }
        }
    }
}

} // namespace

int main() {
    same_inputs_same_bytes();
    families_are_complete();
    tools_land_where_they_belong();
    topics_become_tasks();
    prefixes_and_registered_skills();
    paths_bind();
    std::cout << "automation skills tests passed\n";
    return 0;
}

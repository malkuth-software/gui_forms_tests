// The kernel lab's split (README.md, "The split"): `corpus_split <corpus>`
// makes `<corpus>.kinds/`, one file per kind with only the items a proof
// takes, in one pass over the corpus. A proof given the corpus makes the
// split itself when it is missing or stale; the setup runs this program
// once after the capture so the first proof is as quick as the rest.
// Returns 0 when the split is in place, 2 otherwise.

#include "corpus_split_files.hpp"

#include <filesystem>
#include <iostream>
#include <string>

#ifndef GUI_FORMS_KERNEL_LAB_BASE_COMMIT
#define GUI_FORMS_KERNEL_LAB_BASE_COMMIT "unknown"
#endif

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: corpus_split <corpus file>\n";
        return 2;
    }
    std::string problem;
    const std::filesystem::path folder =
        gui_forms_tests::kernel_lab::ensure_split(std::filesystem::path(argv[1]), GUI_FORMS_KERNEL_LAB_BASE_COMMIT, problem);
    if (folder.empty()) {
        std::cerr << "corpus_split: " << problem << '\n';
        return 2;
    }
    std::cout << "kernel_lab split=" << folder.string() << " base=" << GUI_FORMS_KERNEL_LAB_BASE_COMMIT << '\n';
    return 0;
}

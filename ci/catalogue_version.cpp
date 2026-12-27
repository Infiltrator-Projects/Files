// SPDX-License-Identifier: GPL-3.0-or-later
#include "record.hpp"
int main() try {
    auto catalogue=records::load();
    for (const auto &entry:catalogue.array()) {
        if (!entry.fields.count("id") || entry.at("id").text()!="files") continue;
        std::cout << entry.at("version").line() << '\n';
        return 0;
    }
    return 1;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}

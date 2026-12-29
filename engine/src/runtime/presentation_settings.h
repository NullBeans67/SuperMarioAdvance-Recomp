#pragma once

#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace gbarecomp {

// Update only the given [Launcher] keys. Preserve controller bindings, save
// paths and every other launcher's setting in the same INI file.
inline void save_launcher_settings(const std::string& path,
                                   const std::vector<std::pair<std::string, std::string>>& values) {
    if (path.empty()) return;
    std::vector<std::string> lines;
    std::ifstream input(path);
    std::string line;
    bool launcher = false;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto start = line.find_first_not_of(" \t");
        if (start != std::string::npos && line[start] == '[')
            launcher = line.compare(start, 10, "[Launcher]") == 0;
        if (launcher && start != std::string::npos) {
            const auto eq = line.find('=', start);
            if (eq != std::string::npos) {
                const auto end = line.find_last_not_of(" \t", eq - 1);
                const auto key = line.substr(start, end - start + 1);
                bool ours = false;
                for (const auto& v : values) ours = ours || key == v.first;
                if (ours) continue;
            }
        }
        lines.push_back(line);
    }
    input.close();
    std::ofstream output(path, std::ios::trunc);
    if (!output) return;
    bool inserted = false;
    for (const auto& kept : lines) {
        output << kept << '\n';
        const auto start = kept.find_first_not_of(" \t");
        if (!inserted && start != std::string::npos && kept.compare(start, 10, "[Launcher]") == 0) {
            for (const auto& v : values) output << v.first << " = " << v.second << '\n';
            inserted = true;
        }
    }
    if (!inserted) {
        output << "\n[Launcher]\n";
        for (const auto& v : values) output << v.first << " = " << v.second << '\n';
    }
}

inline void save_presentation_settings(const std::string& path, bool integer_scale,
                                       bool scanlines, int strength) {
    save_launcher_settings(path, {{"integer_scale", integer_scale ? "1" : "0"},
        {"scanlines", scanlines ? "1" : "0"}, {"scanline_strength", std::to_string(strength)}});
}

} // namespace gbarecomp

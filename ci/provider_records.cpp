// SPDX-License-Identifier: GPL-3.0-or-later
// Development only. Validate structured records before passing fixed fields to the shell.
#include "record.hpp"
#include <algorithm>
#include <regex>
#include <set>
using namespace records;
const std::regex version(R"([0-9]+\.[0-9]+\.[0-9]+)");
const std::regex digest("[0-9a-f]{64}");
static string filename(const Value &entry, const string &v) {
    require(std::regex_match(v, version), "Invalid provider version");
    return entry.at("package").line()+"_"+v+"_amd64.deb";
}
int main(int argc, char **argv) try {
    require(argc >= 3, "Expected action and catalogue");
    const string mode = argv[1];
    auto catalogue = load(argv[2]);
    std::map<string,Value> entries;
    std::set<string> ids;
    const std::regex validRepo("(Calendar|Clock)-[A-Za-z0-9-]+");
    require(catalogue.array().size() == 54, "Expected 54 providers");
    for (auto &e : catalogue.items) {
        string repo = e.at("repository").line();
        require(std::regex_match(repo,validRepo), "Invalid repository");
        for (char &c : repo) if (c >= 'A' && c <= 'Z') c += 'a'-'A';
        auto id = e.at("kind").line()+":"+e.at("id").line();
        require(ids.insert(id).second, "Repeated provider identity");
        const string pkg = e.at("package").line();
        require(pkg == "infiltrator-"+repo && entries.emplace(pkg,e).second, "Provider package mismatch");
        if (e.fields.count("minimum_version"))
            require(std::regex_match(e.at("minimum_version").line(),version), "Invalid minimum");
    }
    if (mode == "select") {
        std::set<string> wanted;
        for (int i=3; i<argc; ++i)
            require(ids.count(argv[i]) && wanted.insert(argv[i]).second, "Invalid or duplicate provider selection");
        for (const auto &e : catalogue.items) {
            if (!wanted.empty() && !wanted.count(e.at("kind").text()+":"+e.at("id").text())) continue;
            std::cout << e.at("repository").line() << '\t' << e.at("package").line() << '\t'
                      << (e.fields.count("minimum_version") ? e.at("minimum_version").line() : "1.0.0") << '\n';
        }
    } else if (mode == "release" && argc == 5) {
        auto entry = entries.at(argv[3]);
        auto release = load();
        const auto &tag = release.at("tag_name").line();
        require(tag.front() == 'v' && !release.at("draft").flag() && !release.at("prerelease").flag(),
                "Expected a stable release");
        string v = tag.substr(1), deb = filename(entry,v);
        string slug = entry.at("package").text().substr(12)+"-"+v;
        std::set<string> names;
        const Value *asset = nullptr;
        for (auto &file : release.at("assets").array()) {
            const auto &name = file.at("name").line();
            require(names.insert(name).second, "Duplicate asset");
            if (name == deb) asset = &file;
        }
        names.erase(slug+"-source.zip");
        require(asset && names == std::set<string>{deb, slug+"-native-installer.run"}, "Release assets mismatch");
        string hash = asset->at("digest").line();
        auto bytes = asset->at("size").count();
        string url = "https://github.com/Infiltrator-Projects/"+entry.at("repository").line()+
                     "/releases/download/"+tag+"/"+deb;
        require(hash.substr(0,7) == "sha256:" && std::regex_match(hash.substr(7),digest) && bytes > 0 &&
                asset->at("browser_download_url").text() == url, "Invalid release metadata");
        entry.fields["version"] = Reader(quote(v)).parse();
        entry.fields["filename"] = Reader(quote(deb)).parse();
        entry.fields["sha256"] = Reader(quote(hash.substr(7))).parse();
        entry.fields["size"] = asset->at("size");
        std::ofstream record(argv[4]);
        record << encode(entry) << '\n';
        record.close();
        require(bool(record), "Cannot write provider record");
        std::cout << v << '\t' << deb << '\t' << hash.substr(7) << '\t' << bytes << '\t' << url << '\n';
    } else if (mode == "verify" && argc == 4) {
        auto snapshot = load(argv[3]);
        require(!snapshot.array().empty(), "Empty provider snapshot");
        for (const auto &r : snapshot.items) {
            const string pkg = r.at("package").line();
            require(entries.count(pkg), "Duplicate or unknown provider "+pkg);
            auto &expected = entries.at(pkg);
            for (auto &pair : expected.fields)
                require(r.at(pair.first) == pair.second, "Catalogue mismatch for "+pkg);
            auto v = r.at("version").line(), deb=filename(expected,v);
            auto hash = r.at("sha256").line();
            auto bytes = r.at("size").count();
            require(r.at("filename").line() == deb && std::regex_match(hash,digest) && bytes>0,
                    "Invalid provider snapshot metadata");
            std::cout << pkg << '\t' << v << '\t' << deb << '\t' << hash << '\t' << bytes << '\n';
            entries.erase(pkg);
        }
    } else throw std::runtime_error("Invalid provider check");
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}

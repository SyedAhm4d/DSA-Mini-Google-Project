// ingest_parser.cpp — Contract 3 POST /ingest request parsing (Rafay).
#include "ingest_parser.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

#include "json.hpp"

namespace dsa {

namespace {

std::string trim_copy(const std::string& s) {
    std::size_t start = 0;
    while (start < s.size() &&
           std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    std::size_t end = s.size();
    while (end > start &&
           std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string lower_copy(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

ParseIngestResult parse_json_payload(const std::string& raw) {
    ParseIngestResult res;
    nlohmann::json j;
    try {
        j = nlohmann::json::parse(raw);
    } catch (const std::exception& e) {
        res.error = std::string("invalid JSON: ") + e.what();
        return res;
    }

    if (!j.is_object()) {
        res.error = "JSON body must be an object";
        return res;
    }

    res.doc.title = trim_copy(j.value("title", std::string{}));
    res.doc.body = trim_copy(j.value("body", std::string{}));
    if (res.doc.title.empty() || res.doc.body.empty()) {
        res.error = "title and body are required";
        return res;
    }

    if (j.contains("tags") && j["tags"].is_array()) {
        for (const auto& t : j["tags"]) {
            if (t.is_string()) {
                std::string clean = trim_copy(t.get<std::string>());
                if (!clean.empty()) res.doc.tags.push_back(std::move(clean));
            }
        }
    }

    if (j.contains("score") && j["score"].is_number_integer()) {
        res.doc.score = j["score"].get<std::int32_t>();
    }
    if (j.contains("views") && j["views"].is_number_integer()) {
        auto v = j["views"].get<std::int64_t>();
        res.doc.views = v > 0 ? static_cast<std::uint32_t>(v) : 0;
    }
    if (j.contains("timestamp") && j["timestamp"].is_number_integer()) {
        auto ts = j["timestamp"].get<std::int64_t>();
        res.doc.timestamp = ts > 0 ? static_cast<std::uint32_t>(ts) : 0;
    }

    const std::string src = lower_copy(j.value("source", std::string("gaming")));
    if (src == "nust") {
        res.doc.src_flag = 1;
    } else if (src == "gaming") {
        res.doc.src_flag = 0;
    } else {
        res.error = "source must be \"gaming\" or \"nust\"";
        return res;
    }

    res.ok = true;
    return res;
}

ParseIngestResult parse_text_payload(const std::string& raw) {
    ParseIngestResult res;
    std::istringstream iss(raw);
    std::string line;
    std::string title;
    std::string body;

    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (title.empty()) {
            std::string trimmed = trim_copy(line);
            if (!trimmed.empty()) title = std::move(trimmed);
        } else {
            if (!body.empty()) body.push_back('\n');
            body.append(line);
        }
    }

    body = trim_copy(body);
    if (title.empty()) {
        res.error = "text document is empty";
        return res;
    }
    if (body.empty()) {
        // Allow single-line text files by using the title line as body too.
        body = title;
    }

    res.doc.title = std::move(title);
    res.doc.body = std::move(body);
    res.doc.src_flag = 0;
    res.ok = true;
    return res;
}

}  // namespace

ParseIngestResult parse_ingest_request(const httplib::Request& req) {
    const std::string ct = lower_copy(req.get_header_value("Content-Type"));

    if (ct.find("multipart/form-data") != std::string::npos) {
        if (!req.has_file("file")) {
            return ParseIngestResult{false, {}, "missing multipart 'file' field"};
        }
        const auto& file = req.get_file_value("file");
        const std::string fname = lower_copy(file.filename);
        const std::string ftype = lower_copy(file.content_type);
        if (fname.ends_with(".json") ||
            ftype.find("application/json") != std::string::npos) {
            return parse_json_payload(file.content);
        }
        return parse_text_payload(file.content);
    }

    if (ct.find("text/plain") != std::string::npos) {
        return parse_text_payload(req.body);
    }

    // Default / application/json
    return parse_json_payload(req.body);
}

}  // namespace dsa

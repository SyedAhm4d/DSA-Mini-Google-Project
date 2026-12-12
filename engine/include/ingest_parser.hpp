// ingest_parser.hpp — Contract 3 POST /ingest request parsing (Rafay).
// Supports application/json, text/plain, and multipart/form-data (.json / .txt).
#pragma once

#include <string>

#include "delta_index.hpp"
#include "httplib.h"

namespace dsa {

struct ParseIngestResult {
    bool ok = false;
    IngestDoc doc;
    std::string error;
};

ParseIngestResult parse_ingest_request(const httplib::Request& req);

}  // namespace dsa

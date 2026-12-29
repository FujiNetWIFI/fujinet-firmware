// Stand-in for lib/utils/utils.h: the helpers the WebDAV path needs.
#pragma once
#include <optional>
#include <string>

std::string util_get_canonical_path(std::string path);
std::optional<int> util_stoi(const std::string &s);
std::string util_html_escape(const std::string &s);

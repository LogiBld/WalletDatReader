// WalletDatReader.cpp - Main implementation file
#include "WalletDatReader.h"
#include <iostream>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <regex>
#include <ctime>
#include <cstring>
#include <stdexcept>

#ifdef _WIN32
    #define NOMINMAX
    #include <windows.h>
    #undef ERROR  // Undefine ERROR macro to avoid conflict with enum value
#else
    #include <sys/mman.h>
    #include <sys/stat.h>
    #include <fcntl.h>
    #include <unistd.h>
#endif

// ==================== Configuration Initialization ====================
Config::LogLevel Config::log_level = Config::LogLevel::INFO;
std::string Config::log_file = "";

// ==================== Constant Definitions ====================
namespace Constants {
    const std::vector<uint8_t> SQLITE_HEADER = {
        'S', 'Q', 'L', 'i', 't', 'e', ' ', 'f', 'o', 'r', 'm', 'a', 't', ' ', '3', '\0'
    };
    
    const std::vector<uint8_t> WALLET_VERSION_MARKER = {'v', 'e', 'r', 's', 'i', 'o', 'n'};
    const std::vector<uint8_t> WALLET_VERSION_MARKER_ALT = {'\x07', 'v', 'e', 'r', 's', 'i', 'o', 'n'};
    const std::vector<uint8_t> ENCRYPTION_MARKER = {'m', 'k', 'e', 'y'};
    const std::vector<uint8_t> ENCRYPTION_MARKER_ALT = {'\x04', 'm', 'k', 'e', 'y'};
    const std::vector<uint8_t> CLIENT_USER_AGENT_MARKER = {'\x08', 'c', 'l', 'i', 'e', 'n', 't', 'u', 's', 'e', 'r', 'a', 'g', 'e', 'n', 't'};
    
    // Version -> Bitcoin Core mapping table
    const std::map<int, std::string> WALLET_VERSION_TO_CORE_VERSION = {
        {40000, "v0.4.0"}, {50000, "v0.5.0"}, {60000, "v0.6.0"},
        {70100, "v0.7.0"}, {80100, "v0.8.0"}, {90200, "v0.9.0"},
        {109900, "v0.10.0"}, {139900, "v0.13.0"}, {169900, "v0.16.0"},
        {179900, "v0.17.0"}, {189900, "v0.18.0"}, {199900, "v0.19.0"},
        {209900, "v0.20.0"}, {219900, "v0.21.0"},
        {220000, "v22.0.0"}, {220100, "v22.1.0"}, {230000, "v23.0.0"},
        {230100, "v23.1.0"}, {240000, "v24.0.0"}, {240100, "v24.1.0"},
        {250000, "v25.0.0"}, {250100, "v25.1.0"}, {260000, "v26.0.0"},
        {260100, "v26.1.0"}, {270000, "v27.0.0"}, {270100, "v27.1.0"},
        {280000, "v28.0.0"}, {280100, "v28.1.0"}, {290000, "v29.0.0"},
    };
    
    // Version range mapping
    const std::vector<std::pair<int, std::string>> VERSION_RANGES = {
        {169900, "v0.16+"}, {139900, "v0.13+"}, {109900, "v0.10+"},
        {90200, "v0.9+"}, {80100, "v0.8+"}, {70100, "v0.7+"},
        {60000, "v0.6+"}, {50000, "v0.5+"}, {40000, "v0.4+"},
    };
    
    // Pre-compiled regex patterns for better performance
    static const std::regex ADDRESS_PATTERN(
        R"((?:[13][a-km-zA-HJ-NP-Z1-9]{25,34}|bc1[02-9ac-hj-np-z]{39,59}|bc1p[02-9ac-hj-np-z]{59,87}))"
    );
    
    static const std::regex VERSION_PATTERN(R"((?:version|walletversion|nversion|clientversion))", 
                                    std::regex::icase);
    static const std::regex CORE_VERSION_PATTERN(R"(v[\d\.]+)");
    static const std::regex CLIENT_VERSION_PATTERN(R"(v(\d+)\.(\d+))");
    static const std::regex DIGIT_PATTERN(R"(\d{3,7})");
    static const std::regex SAFE_IDENTIFIER_PATTERN(R"(^[a-zA-Z_][a-zA-Z0-9_]*$)");
}

// ==================== Exception Class Implementation ====================
WalletReadError::WalletReadError(const std::string& message, 
                               const std::exception* original_error)
    : message_(message) {
    if (original_error) {
        original_error_ = std::make_unique<std::exception>(*original_error);
    }
}

const char* WalletReadError::what() const noexcept {
    return message_.c_str();
}

const std::exception* WalletReadError::getOriginalError() const {
    return original_error_.get();
}

FileNotExistsError::FileNotExistsError(const std::string& filepath)
    : WalletReadError("File not found: " + filepath) {}

InvalidWalletFormatError::InvalidWalletFormatError(const std::string& message)
    : WalletReadError("Invalid wallet format: " + message) {}

SerializationError::SerializationError(const std::string& message)
    : WalletReadError("Serialization error: " + message) {}

ExportError::ExportError(const std::string& message)
    : WalletReadError("Export error: " + message) {}

// ==================== Logging System Implementation ====================
Config::LogLevel Logger::current_level_ = Config::LogLevel::INFO;
std::string Logger::log_file_ = "";
std::mutex Logger::log_mutex_;

void Logger::setup(Config::LogLevel level, const std::string& log_file) {
    current_level_ = level;
    log_file_ = log_file;
}

std::string Logger::levelToString(Config::LogLevel level) {
    switch (level) {
        case Config::LogLevel::DEBUG:   return "DEBUG";
        case Config::LogLevel::INFO:    return "INFO";
        case Config::LogLevel::WARNING: return "WARNING";
        case Config::LogLevel::ERROR:   return "ERROR";
        default: return "UNKNOWN";
    }
}

std::string Logger::getCurrentTimestamp() {
    auto now = std::chrono::system_clock::now();
    auto time_t_now = std::chrono::system_clock::to_time_t(now);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()) % 1000;
    
    std::tm tm_buf;
#ifdef _WIN32
    localtime_s(&tm_buf, &time_t_now);
#else
    localtime_r(&time_t_now, &tm_buf);
#endif
    
    std::ostringstream oss;
    oss << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S");
    oss << '.' << std::setfill('0') << std::setw(3) << ms.count();
    return oss.str();
}

void Logger::log(Config::LogLevel level, const std::string& module_name, 
                const std::string& message) {
    if (level < current_level_) return;
    
    std::lock_guard<std::mutex> lock(log_mutex_);
    
    std::string log_line = "[" + getCurrentTimestamp() + "] [" + 
                          levelToString(level) + "] [" + module_name + "] " + 
                          message;
    
    std::cout << log_line << std::endl;
    
    if (!log_file_.empty()) {
        try {
            std::ofstream log_file(log_file_, std::ios::app);
            if (log_file.is_open()) {
                log_file << log_line << std::endl;
            }
        } catch (...) {
            // Ignore log file write errors
        }
    }
}

void Logger::debug(const std::string& module_name, const std::string& message) {
    log(Config::LogLevel::DEBUG, module_name, message);
}

void Logger::info(const std::string& module_name, const std::string& message) {
    log(Config::LogLevel::INFO, module_name, message);
}

void Logger::warning(const std::string& module_name, const std::string& message) {
    log(Config::LogLevel::WARNING, module_name, message);
}

void Logger::error(const std::string& module_name, const std::string& message) {
    log(Config::LogLevel::ERROR, module_name, message);
}

// ==================== SQLite Wallet Reader Implementation ====================
#ifdef HAVE_SQLITE3

SQLiteWalletReader::SQLiteWalletReader() {}

SQLiteWalletReader::~SQLiteWalletReader() {}

bool SQLiteWalletReader::isSqliteFile(const std::string& path) {
    try {
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open()) return false;
        
        std::vector<uint8_t> header(Constants::SQLITE_HEADER.size());
        file.read(reinterpret_cast<char*>(header.data()), header.size());
        
        return header == Constants::SQLITE_HEADER;
    } catch (const std::exception& e) {
        Logger::debug("SQLiteWalletReader", std::string("isSqliteFile failed: ") + e.what());
        return false;
    }
}

SQLiteWalletReader::SqliteConnPtr SQLiteWalletReader::getConnection(const std::string& path) {
    sqlite3* conn = nullptr;
    std::string uri = "file:" + path + "?mode=ro";
    
    int rc = sqlite3_open_v2(uri.c_str(), &conn, SQLITE_OPEN_READONLY, nullptr);
    if (rc != SQLITE_OK) {
        throw WalletReadError("Cannot open SQLite database: " + std::string(sqlite3_errmsg(conn)));
    }
    
    return SqliteConnPtr(conn);
}

std::optional<int> SQLiteWalletReader::parseValue(const std::string& value) {
    // Try to parse integer value
    try {
        int val = std::stoi(value);
        if (val >= Config::MIN_VALID_VERSION && val <= Config::MAX_WALLET_VERSION) {
            return val;
        }
    } catch (const std::exception& e) {
        // Try to extract number from string
        try {
            std::smatch match;
            if (std::regex_search(value, match, Constants::DIGIT_PATTERN)) {
                int val = std::stoi(match.str());
                if (val >= Config::MIN_VALID_VERSION && val <= Config::MAX_WALLET_VERSION) {
                    return val;
                }
            }
        } catch (const std::exception& inner_e) {
            Logger::debug("SQLiteWalletReader", 
                std::string("parseValue regex fallback failed: ") + inner_e.what());
        }
    }
    return std::nullopt;
}

bool SQLiteWalletReader::isValidIdentifier(const std::string& name) {
    return std::regex_match(name, Constants::SAFE_IDENTIFIER_PATTERN);
}

std::string SQLiteWalletReader::quoteIdentifier(const std::string& name) {
    std::string escaped = name;
    size_t pos = 0;
    while ((pos = escaped.find('"', pos)) != std::string::npos) {
        escaped.replace(pos, 1, "\"\"");
        pos += 2;
    }
    return "\"" + escaped + "\"";
}

std::optional<int> SQLiteWalletReader::readVersion(const std::string& path) {
    try {
        auto conn = getConnection(path);
        
        // Check main table
        const char* sql_check = "SELECT name FROM sqlite_master WHERE type='table' AND name='main'";
        sqlite3_stmt* stmt = nullptr;
        
        if (sqlite3_prepare_v2(conn.get(), sql_check, -1, &stmt, nullptr) == SQLITE_OK) {
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                sqlite3_finalize(stmt);
                
                // Query clientversion
                const char* sql_version = "SELECT value FROM main WHERE key='clientversion'";
                if (sqlite3_prepare_v2(conn.get(), sql_version, -1, &stmt, nullptr) == SQLITE_OK) {
                    if (sqlite3_step(stmt) == SQLITE_ROW) {
                        const unsigned char* text = sqlite3_column_text(stmt, 0);
                        if (text) {
                            std::string value(reinterpret_cast<const char*>(text));
                            auto version = parseValue(value);
                            if (version.has_value()) {
                                sqlite3_finalize(stmt);
                                return version;
                            }
                        }
                    }
                    sqlite3_finalize(stmt);
                }
            } else {
                sqlite3_finalize(stmt);
            }
        }
        
        // Iterate through all user tables
        const char* sql_tables = "SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'";
        if (sqlite3_prepare_v2(conn.get(), sql_tables, -1, &stmt, nullptr) != SQLITE_OK) {
            return std::nullopt;
        }
        
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const unsigned char* table_name = sqlite3_column_text(stmt, 0);
            if (!table_name) continue;
            
            std::string tbl_name(reinterpret_cast<const char*>(table_name));
            if (!isValidIdentifier(tbl_name)) continue;
            
            std::string quoted_tbl = quoteIdentifier(tbl_name);
            std::string pragma_sql = "PRAGMA table_info(" + quoted_tbl + ")";
            
            sqlite3_stmt* pragma_stmt = nullptr;
            if (sqlite3_prepare_v2(conn.get(), pragma_sql.c_str(), -1, &pragma_stmt, nullptr) != SQLITE_OK) {
                continue;
            }
            
            while (sqlite3_step(pragma_stmt) == SQLITE_ROW) {
                const unsigned char* col_name = sqlite3_column_text(pragma_stmt, 1);
                if (!col_name) continue;
                
                std::string col_name_str(reinterpret_cast<const char*>(col_name));
                if (!isValidIdentifier(col_name_str)) continue;
                
                if (std::regex_search(col_name_str, Constants::VERSION_PATTERN)) {
                    std::string quoted_col = quoteIdentifier(col_name_str);
                    std::string select_sql = "SELECT " + quoted_col + " FROM " + 
                                           quoted_tbl + " LIMIT " + 
                                           std::to_string(Config::SQLITE_QUERY_LIMIT);
                    
                    sqlite3_stmt* select_stmt = nullptr;
                    if (sqlite3_prepare_v2(conn.get(), select_sql.c_str(), -1, &select_stmt, nullptr) == SQLITE_OK) {
                        while (sqlite3_step(select_stmt) == SQLITE_ROW) {
                            const unsigned char* value = sqlite3_column_text(select_stmt, 0);
                            if (value) {
                                std::string value_str(reinterpret_cast<const char*>(value));
                                auto version = parseValue(value_str);
                                if (version.has_value()) {
                                    sqlite3_finalize(select_stmt);
                                    sqlite3_finalize(pragma_stmt);
                                    sqlite3_finalize(stmt);
                                    return version;
                                }
                            }
                        }
                        sqlite3_finalize(select_stmt);
                    }
                }
            }
            sqlite3_finalize(pragma_stmt);
        }
        sqlite3_finalize(stmt);
        
        return std::nullopt;
        
    } catch (const WalletReadError&) {
        throw;
    } catch (const std::exception& e) {
        Logger::error("SQLiteWalletReader", std::string("SQLite wallet read failed: ") + e.what());
        throw WalletReadError(std::string("SQLite wallet read failed: ") + e.what(), &e);
    }
}

bool SQLiteWalletReader::checkEncrypted(const std::string& path) {
    try {
        auto conn = getConnection(path);
        
        const char* sql = "SELECT name FROM sqlite_master WHERE type='table' AND name='main'";
        sqlite3_stmt* stmt = nullptr;
        
        if (sqlite3_prepare_v2(conn.get(), sql, -1, &stmt, nullptr) == SQLITE_OK) {
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                sqlite3_finalize(stmt);
                
                const char* check_sql = "SELECT key FROM main WHERE key LIKE '%mkey%'";
                if (sqlite3_prepare_v2(conn.get(), check_sql, -1, &stmt, nullptr) == SQLITE_OK) {
                    bool encrypted = (sqlite3_step(stmt) == SQLITE_ROW);
                    sqlite3_finalize(stmt);
                    return encrypted;
                }
            } else {
                sqlite3_finalize(stmt);
            }
        }
        return false;
    } catch (...) {
        Logger::debug("SQLiteWalletReader", "Encryption detection failed");
        return false;
    }
}

std::vector<std::string> SQLiteWalletReader::extractAddresses(const std::string& path) {
    std::set<std::string> addresses;
    
    try {
        auto conn = getConnection(path);
        sqlite3_stmt* stmt = nullptr;
        
        // Check main table
        const char* sql_check = "SELECT name FROM sqlite_master WHERE type='table' AND name='main'";
        if (sqlite3_prepare_v2(conn.get(), sql_check, -1, &stmt, nullptr) == SQLITE_OK) {
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                sqlite3_finalize(stmt);
                
                for (const auto& field : {"value", "key"}) {
                    std::string sql = "SELECT " + std::string(field) + " FROM main LIMIT " + 
                                     std::to_string(Config::ADDRESS_EXTRACT_LIMIT);
                    
                    if (sqlite3_prepare_v2(conn.get(), sql.c_str(), -1, &stmt, nullptr) == SQLITE_OK) {
                        while (sqlite3_step(stmt) == SQLITE_ROW) {
                            const unsigned char* text = sqlite3_column_text(stmt, 0);
                            if (text) {
                                std::string text_str(reinterpret_cast<const char*>(text));
                                auto begin = std::sregex_iterator(text_str.begin(), text_str.end(), 
                                                                 Constants::ADDRESS_PATTERN);
                                auto end = std::sregex_iterator();
                                for (auto it = begin; it != end; ++it) {
                                    addresses.insert(it->str());
                                }
                            }
                        }
                        sqlite3_finalize(stmt);
                    }
                }
            } else {
                sqlite3_finalize(stmt);
            }
        }
        
        // Iterate through other tables
        const char* sql_tables = "SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'";
        if (sqlite3_prepare_v2(conn.get(), sql_tables, -1, &stmt, nullptr) == SQLITE_OK) {
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                const unsigned char* table_name = sqlite3_column_text(stmt, 0);
                if (!table_name) continue;
                
                std::string tbl_name(reinterpret_cast<const char*>(table_name));
                if (!isValidIdentifier(tbl_name)) continue;
                
                std::string quoted_tbl = quoteIdentifier(tbl_name);
                std::string pragma_sql = "PRAGMA table_info(" + quoted_tbl + ")";
                
                sqlite3_stmt* pragma_stmt = nullptr;
                if (sqlite3_prepare_v2(conn.get(), pragma_sql.c_str(), -1, &pragma_stmt, nullptr) != SQLITE_OK) {
                    continue;
                }
                
                while (sqlite3_step(pragma_stmt) == SQLITE_ROW) {
                    const unsigned char* col_name = sqlite3_column_text(pragma_stmt, 1);
                    const unsigned char* col_type = sqlite3_column_text(pragma_stmt, 2);
                    
                    if (!col_name || !col_type) continue;
                    
                    std::string col_name_str(reinterpret_cast<const char*>(col_name));
                    std::string col_type_str(reinterpret_cast<const char*>(col_type));
                    
                    if (!isValidIdentifier(col_name_str)) continue;
                    
                    // Only check text type columns
                    std::transform(col_type_str.begin(), col_type_str.end(), 
                                 col_type_str.begin(), ::toupper);
                    if (col_type_str != "TEXT" && col_type_str != "VARCHAR" && 
                        col_type_str != "CHAR") {
                        continue;
                    }
                    
                    std::string quoted_col = quoteIdentifier(col_name_str);
                    std::string select_sql = "SELECT DISTINCT " + quoted_col + " FROM " + 
                                           quoted_tbl + " LIMIT 1000";
                    
                    sqlite3_stmt* select_stmt = nullptr;
                    try {
                        if (sqlite3_prepare_v2(conn.get(), select_sql.c_str(), -1, &select_stmt, nullptr) == SQLITE_OK) {
                            while (sqlite3_step(select_stmt) == SQLITE_ROW) {
                                const unsigned char* text = sqlite3_column_text(select_stmt, 0);
                                if (text) {
                                    std::string text_str(reinterpret_cast<const char*>(text));
                                    auto begin = std::sregex_iterator(text_str.begin(), text_str.end(), 
                                                                     Constants::ADDRESS_PATTERN);
                                    auto end = std::sregex_iterator();
                                    for (auto it = begin; it != end; ++it) {
                                        addresses.insert(it->str());
                                    }
                                }
                            }
                            sqlite3_finalize(select_stmt);
                        }
                    } catch (...) {
                        Logger::debug("SQLiteWalletReader", 
                                    "Address extraction failed (" + tbl_name + "." + col_name_str + ")");
                        if (select_stmt) sqlite3_finalize(select_stmt);
                        continue;
                    }
                }
                sqlite3_finalize(pragma_stmt);
            }
            sqlite3_finalize(stmt);
        }
        
    } catch (const std::exception& e) {
        Logger::debug("SQLiteWalletReader", std::string("Address extraction failed: ") + e.what());
    }
    
    return std::vector<std::string>(addresses.begin(), addresses.end());
}

#endif // HAVE_SQLITE3

// ==================== Berkeley DB Wallet Reader Implementation ====================
bool BerkeleyDBWalletReader::isBerkeleyDBFile(const std::string& path) {
    try {
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open()) return false;
        
        uint8_t magic[4];
        file.read(reinterpret_cast<char*>(magic), 4);
        
        // BTree file header: 0x00061561 (little-endian: 61 15 06 00)
        return magic[0] == 0x61 && magic[1] == 0x15 && 
               magic[2] == 0x06 && magic[3] == 0x00;
    } catch (...) {
        return false;
    }
}

BerkeleyDBWalletReader::CompactSize BerkeleyDBWalletReader::parseCompactSize(
    const std::vector<uint8_t>& data, size_t offset) {
    
    if (offset >= data.size()) {
        return {std::nullopt, offset};
    }
    
    uint8_t size_byte = data[offset];
    offset++;
    
    if (size_byte < 253) {
        return {static_cast<size_t>(size_byte), offset};
    } else if (size_byte == 253 && offset + 2 <= data.size()) {
        uint16_t length = static_cast<uint16_t>(data[offset]) | 
                         (static_cast<uint16_t>(data[offset + 1]) << 8);
        return {static_cast<size_t>(length), offset + 2};
    } else if (size_byte == 254 && offset + 4 <= data.size()) {
        uint32_t length = static_cast<uint32_t>(data[offset]) |
                         (static_cast<uint32_t>(data[offset + 1]) << 8) |
                         (static_cast<uint32_t>(data[offset + 2]) << 16) |
                         (static_cast<uint32_t>(data[offset + 3]) << 24);
        return {static_cast<size_t>(length), offset + 4};
    } else if (size_byte == 255 && offset + 8 <= data.size()) {
        uint64_t length = static_cast<uint64_t>(data[offset]) |
                         (static_cast<uint64_t>(data[offset + 1]) << 8) |
                         (static_cast<uint64_t>(data[offset + 2]) << 16) |
                         (static_cast<uint64_t>(data[offset + 3]) << 24) |
                         (static_cast<uint64_t>(data[offset + 4]) << 32) |
                         (static_cast<uint64_t>(data[offset + 5]) << 40) |
                         (static_cast<uint64_t>(data[offset + 6]) << 48) |
                         (static_cast<uint64_t>(data[offset + 7]) << 56);
        return {static_cast<size_t>(length), offset + 8};
    } else {
        return {std::nullopt, offset};
    }
}

// Helper function to parse version from bytes at a given offset
// This extracts common logic to reduce code duplication
static std::optional<int> parseVersionFromBytes(const uint8_t* data, size_t offset, size_t data_size) {
    if (offset + 4 > data_size) {
        return std::nullopt;
    }
    
    // Try both little-endian and big-endian
    for (const auto& endian : {"little", "big"}) {
        uint32_t version_value = 0;
        if (endian == std::string("little")) {
            version_value = static_cast<uint32_t>(data[offset]) |
                           (static_cast<uint32_t>(data[offset + 1]) << 8) |
                           (static_cast<uint32_t>(data[offset + 2]) << 16) |
                           (static_cast<uint32_t>(data[offset + 3]) << 24);
        } else {
            version_value = (static_cast<uint32_t>(data[offset]) << 24) |
                           (static_cast<uint32_t>(data[offset + 1]) << 16) |
                           (static_cast<uint32_t>(data[offset + 2]) << 8) |
                           (static_cast<uint32_t>(data[offset + 3]));
        }
        
        if (version_value >= Config::MIN_WALLET_VERSION && 
            version_value <= Config::MAX_WALLET_VERSION) {
            return static_cast<int>(version_value);
        }
    }
    
    return std::nullopt;
}

std::optional<int> BerkeleyDBWalletReader::searchVersionInBytes(
    const std::vector<uint8_t>& data) {
    
    size_t pos = 0;
    while (true) {
        // Search for \x07version marker
        auto it = std::search(data.begin() + pos, data.end(),
                             Constants::WALLET_VERSION_MARKER_ALT.begin(),
                             Constants::WALLET_VERSION_MARKER_ALT.end());
        
        if (it == data.end()) break;
        
        size_t idx = std::distance(data.begin(), it);
        size_t offset = idx + Constants::WALLET_VERSION_MARKER_ALT.size();
        
        if (offset >= data.size()) {
            pos = idx + 1;
            continue;
        }
        
        // Skip type byte
        offset++;
        
        // Parse compact length
        auto [length, new_offset] = parseCompactSize(data, offset);
        if (!length.has_value() || new_offset + length.value() > data.size()) {
            pos = idx + 1;
            continue;
        }
        
        if (length.value() == 4) {
            auto version = parseVersionFromBytes(data.data(), new_offset, data.size());
            if (version.has_value()) {
                return version;
            }
        }
        
        pos = idx + 1;
    }
    
    return std::nullopt;
}

std::optional<int> BerkeleyDBWalletReader::searchVersionInMmap(
    const uint8_t* data, size_t size) {
    
    size_t pos = 0;
    while (true) {
        // Search for marker in mmap
        const uint8_t* found = std::search(data + pos, data + size,
                                          Constants::WALLET_VERSION_MARKER_ALT.begin(),
                                          Constants::WALLET_VERSION_MARKER_ALT.end());
        
        if (found == data + size) break;
        
        size_t idx = found - data;
        
        if (idx + 20 > size) {
            pos = idx + 1;
            continue;
        }
        
        size_t offset = idx + Constants::WALLET_VERSION_MARKER_ALT.size();
        offset++; // Skip type byte
        
        // Create temporary vector for parsing
        std::vector<uint8_t> temp_data(data + offset, data + std::min(offset + 10, size));
        auto [length, new_offset] = parseCompactSize(temp_data, 0);
        
        if (!length.has_value() || offset + new_offset + length.value() > size) {
            pos = idx + 1;
            continue;
        }
        
        if (length.value() == 4) {
            size_t ver_offset = offset + new_offset;
            auto version = parseVersionFromBytes(data, ver_offset, size);
            if (version.has_value()) {
                return version;
            }
        }
        
        pos = idx + 1;
    }
    
    return std::nullopt;
}

std::optional<int> BerkeleyDBWalletReader::searchVersionChunked(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) return std::nullopt;
    
    std::vector<uint8_t> leftover;
    
    while (true) {
        std::vector<uint8_t> chunk(Config::CHUNK_SIZE);
        file.read(reinterpret_cast<char*>(chunk.data()), Config::CHUNK_SIZE);
        size_t bytes_read = file.gcount();
        
        if (bytes_read == 0) break;
        
        chunk.resize(bytes_read);
        
        // Merge remaining data with current chunk
        std::vector<uint8_t> combined;
        combined.reserve(leftover.size() + chunk.size());
        combined.insert(combined.end(), leftover.begin(), leftover.end());
        combined.insert(combined.end(), chunk.begin(), chunk.end());
        
        auto version = searchVersionInBytes(combined);
        if (version.has_value()) {
            return version;
        }
        
        // Keep overlap portion
        if (combined.size() > Config::OVERLAP_SIZE) {
            leftover.assign(combined.end() - Config::OVERLAP_SIZE, combined.end());
        } else {
            leftover = combined;
        }
    }
    
    return std::nullopt;
}

std::optional<int> BerkeleyDBWalletReader::readVersion(const std::string& path) {
    try {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file.is_open()) {
            throw FileNotExistsError(path);
        }
        
        size_t file_size = static_cast<size_t>(file.tellg());
        file.seekg(0);
        
        if (file_size <= Config::LARGE_FILE_THRESHOLD) {
            // Read small files directly
            std::vector<uint8_t> data(file_size);
            file.read(reinterpret_cast<char*>(data.data()), file_size);
            return searchVersionInBytes(data);
        } else {
            // Use mmap or chunked reading for large files
#ifdef _WIN32
            // Windows mmap
            HANDLE hFile = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, 
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hFile == INVALID_HANDLE_VALUE) {
                throw WalletReadError("Cannot open file for memory mapping");
            }
            
            HANDLE hMapping = CreateFileMapping(hFile, nullptr, PAGE_READONLY, 0, 0, nullptr);
            if (hMapping == nullptr) {
                CloseHandle(hFile);
                throw WalletReadError("Cannot create file mapping");
            }
            
            const uint8_t* mapped = static_cast<const uint8_t*>(
                MapViewOfFile(hMapping, FILE_MAP_READ, 0, 0, 0));
            
            if (!mapped) {
                UnmapViewOfFile(mapped);
                CloseHandle(hMapping);
                CloseHandle(hFile);
                throw WalletReadError("Cannot map file view");
            }
            
            auto version = searchVersionInMmap(mapped, file_size);
            
            UnmapViewOfFile(mapped);
            CloseHandle(hMapping);
            CloseHandle(hFile);
            
            return version;
#else
            // Unix mmap
            int fd = open(path.c_str(), O_RDONLY);
            if (fd < 0) {
                throw WalletReadError("Cannot open file for memory mapping");
            }
            
            const uint8_t* mapped = static_cast<const uint8_t*>(
                mmap(nullptr, file_size, PROT_READ, MAP_PRIVATE, fd, 0));
            
            if (mapped == MAP_FAILED) {
                close(fd);
                Logger::warning("BerkeleyDBWalletReader", "mmap failed, fallback to chunked reading");
                return searchVersionChunked(path);
            }
            
            auto version = searchVersionInMmap(mapped, file_size);
            
            munmap(const_cast<uint8_t*>(mapped), file_size);
            close(fd);
            
            return version;
#endif
        }
        
    } catch (const WalletReadError&) {
        throw;
    } catch (const std::exception& e) {
        throw WalletReadError(std::string("Berkeley DB wallet read failed: ") + e.what(), &e);
    }
}

bool BerkeleyDBWalletReader::checkEncrypted(const std::string& path) {
    try {
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open()) return false;
        
        // Read first 1MB
        std::vector<uint8_t> data(1024 * 1024);
        file.read(reinterpret_cast<char*>(data.data()), data.size());
        size_t bytes_read = file.gcount();
        data.resize(bytes_read);
        
        // Checking encryption marker
        auto check_marker = [&data](const std::vector<uint8_t>& marker) -> bool {
            return std::search(data.begin(), data.end(),
                              marker.begin(), marker.end()) != data.end();
        };
        
        return check_marker(Constants::ENCRYPTION_MARKER) || 
               check_marker(Constants::ENCRYPTION_MARKER_ALT);
               
    } catch (const std::exception& e) {
        Logger::debug("BerkeleyDBWalletReader", 
            std::string("Encryption detection failed: ") + e.what());
        return false;
    }
}

std::optional<std::string> BerkeleyDBWalletReader::extractClientUserAgent(
    const std::string& path) {
    
    try {
#ifdef _WIN32
        HANDLE hFile = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, 
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hFile == INVALID_HANDLE_VALUE) return std::nullopt;
        
        DWORD fileSize = GetFileSize(hFile, nullptr);
        HANDLE hMapping = CreateFileMapping(hFile, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (hMapping == nullptr) {
            CloseHandle(hFile);
            return std::nullopt;
        }
        
        const uint8_t* mapped = static_cast<const uint8_t*>(
            MapViewOfFile(hMapping, FILE_MAP_READ, 0, 0, 0));
        
        if (!mapped) {
            CloseHandle(hMapping);
            CloseHandle(hFile);
            return std::nullopt;
        }
        
        // Search formarker
        auto it = std::search(mapped, mapped + fileSize,
                             Constants::CLIENT_USER_AGENT_MARKER.begin(),
                             Constants::CLIENT_USER_AGENT_MARKER.end());
        
        std::optional<std::string> result;
        if (it != mapped + fileSize) {
            size_t idx = it - mapped;
            // Search for null terminator
            for (size_t i = idx; i < fileSize; i++) {
                if (mapped[i] == '\0') {
                    result = std::string(reinterpret_cast<const char*>(mapped + idx), i - idx);
                    break;
                }
            }
        }
        
        UnmapViewOfFile(mapped);
        CloseHandle(hMapping);
        CloseHandle(hFile);
        
        return result;
#else
        int fd = open(path.c_str(), O_RDONLY);
        if (fd < 0) return std::nullopt;
        
        struct stat st;
        fstat(fd, &st);
        size_t file_size = st.st_size;
        
        const uint8_t* mapped = static_cast<const uint8_t*>(
            mmap(nullptr, file_size, PROT_READ, MAP_PRIVATE, fd, 0));
        
        if (mapped == MAP_FAILED) {
            close(fd);
            return std::nullopt;
        }
        
        auto it = std::search(mapped, mapped + file_size,
                             Constants::CLIENT_USER_AGENT_MARKER.begin(),
                             Constants::CLIENT_USER_AGENT_MARKER.end());
        
        std::optional<std::string> result;
        if (it != mapped + file_size) {
            size_t idx = it - mapped;
            for (size_t i = idx; i < file_size; i++) {
                if (mapped[i] == '\0') {
                    result = std::string(reinterpret_cast<const char*>(mapped + idx), i - idx);
                    break;
                }
            }
        }
        
        munmap(const_cast<uint8_t*>(mapped), file_size);
        close(fd);
        
        return result;
#endif
        
    } catch (...) {
        Logger::debug("BerkeleyDBWalletReader", "User Agent extraction failed");
        return std::nullopt;
    }
}

std::vector<std::string> BerkeleyDBWalletReader::extractAddresses(const std::string& path) {
    std::set<std::string> addresses;
    
    try {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file.is_open()) return {};
        
        size_t file_size = static_cast<size_t>(file.tellg());
        file.seekg(0);
        
        if (file_size <= Config::LARGE_FILE_THRESHOLD) {
            // Read small files directly
            std::vector<uint8_t> data(file_size);
            file.read(reinterpret_cast<char*>(data.data()), file_size);
            
            // Convert to string and search for addresses
            std::string text_data(data.begin(), data.end());
            auto begin = std::sregex_iterator(text_data.begin(), text_data.end(), 
                                             Constants::ADDRESS_PATTERN);
            auto end = std::sregex_iterator();
            for (auto it = begin; it != end; ++it) {
                addresses.insert(it->str());
            }
        } else {
            // Chunked reading for large files
            std::vector<uint8_t> leftover;
            
            while (true) {
                std::vector<uint8_t> chunk(Config::CHUNK_SIZE);
                file.read(reinterpret_cast<char*>(chunk.data()), Config::CHUNK_SIZE);
                size_t bytes_read = file.gcount();
                
                if (bytes_read == 0) break;
                
                chunk.resize(bytes_read);
                
                std::vector<uint8_t> combined;
                combined.reserve(leftover.size() + chunk.size());
                combined.insert(combined.end(), leftover.begin(), leftover.end());
                combined.insert(combined.end(), chunk.begin(), chunk.end());
                
                std::string text_part(combined.begin(), combined.end());
                auto begin = std::sregex_iterator(text_part.begin(), text_part.end(), 
                                                 Constants::ADDRESS_PATTERN);
                auto end = std::sregex_iterator();
                for (auto it = begin; it != end; ++it) {
                    addresses.insert(it->str());
                }
                
                if (combined.size() > Config::OVERLAP_SIZE) {
                    leftover.assign(combined.end() - Config::OVERLAP_SIZE, combined.end());
                } else {
                    leftover = combined;
                }
            }
        }
        
    } catch (const std::exception& e) {
        Logger::debug("BerkeleyDBWalletReader", std::string("Address extraction failed: ") + e.what());
    }
    
    return std::vector<std::string>(addresses.begin(), addresses.end());
}

// ==================== Helper Functions Implementation ====================
std::optional<int> parseIntegerValue(const std::string& data) {
    // Try direct parsing
    try {
        int val = std::stoi(data);
        if (val >= Config::MIN_VALID_VERSION && val <= Config::MAX_WALLET_VERSION) {
            return val;
        }
    } catch (...) {}
    
    // Try regex extraction
    std::smatch match;
    if (std::regex_search(data, match, Constants::DIGIT_PATTERN)) {
        try {
            int val = std::stoi(match.str());
            if (val >= Config::MIN_VALID_VERSION && val <= Config::MAX_WALLET_VERSION) {
                return val;
            }
        } catch (...) {}
    }
    
    return std::nullopt;
}

std::string estimateYearFromVersion(int version_number) {
    auto it = Constants::WALLET_VERSION_TO_CORE_VERSION.find(version_number);
    if (it != Constants::WALLET_VERSION_TO_CORE_VERSION.end()) {
        return it->second + " (" + std::to_string(version_number) + ")";
    }
    
    if (version_number >= 100000 && version_number <= 999999) {
        int major = version_number / 10000;
        int minor = (version_number / 100) % 100;
        int patch = version_number % 100;
        return "v" + std::to_string(major) + "." + 
               std::to_string(minor) + "." + std::to_string(patch) + 
               " (" + std::to_string(version_number) + ")";
    }
    
    for (const auto& [thr, ver] : Constants::VERSION_RANGES) {
        if (version_number >= thr) {
            return ver + " (" + std::to_string(version_number) + ")";
        }
    }
    
    return "Unknown version (" + std::to_string(version_number) + ")";
}

std::string combineYearEstimates(const std::string& version_display, 
                                const std::optional<int>& file_year) {
    if (!file_year.has_value()) {
        return version_display;
    }
    
    if (version_display.empty()) {
        return std::to_string(file_year.value());
    }
    
    std::smatch core_match;
    if (std::regex_match(version_display, core_match, Constants::CORE_VERSION_PATTERN)) {
        return std::to_string(file_year.value()) + " (File modification time) | Bitcoin Core " + 
               core_match.str() + " (Wallet version)";
    }
    
    return std::to_string(file_year.value()) + " (File modification time)";
}

std::string formatClientVersion(int version_number) {
    auto it = Constants::WALLET_VERSION_TO_CORE_VERSION.find(version_number);
    if (it != Constants::WALLET_VERSION_TO_CORE_VERSION.end()) {
        std::smatch match;
        if (std::regex_match(it->second, match, Constants::CLIENT_VERSION_PATTERN)) {
            return "Bitcoin Core v" + match[1].str() + "." + match[2].str();
        } else {
            return "Bitcoin Core " + it->second;
        }
    }
    
    for (const auto& [thr, ver] : Constants::VERSION_RANGES) {
        if (version_number >= thr) {
            std::string base_ver = ver;
            if (!base_ver.empty() && base_ver.back() == '+') {
                base_ver.pop_back();
            }
            return "Bitcoin Core " + base_ver;
        }
    }
    
    int major = version_number / 10000;
    int minor = (version_number / 100) % 100;
    if (major >= 0 && major <= 99 && minor >= 0 && minor <= 99) {
        return "Bitcoin Core v" + std::to_string(major) + "." + std::to_string(minor);
    }
    
    return "Bitcoin Core Unknown version";
}

void safePrint(const std::string& message) {
    std::cout << message << std::flush;
}

void safePrintLine(const std::string& message) {
    std::cout << message << std::endl;
}

std::string formatFileSize(double size_mb) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << size_mb << " MB";
    return oss.str();
}

std::string getCurrentTimestamp() {
    auto now = std::chrono::system_clock::now();
    auto time_t_now = std::chrono::system_clock::to_time_t(now);
    
    std::tm tm_buf;
#ifdef _WIN32
    localtime_s(&tm_buf, &time_t_now);
#else
    localtime_r(&time_t_now, &tm_buf);
#endif
    
    std::ostringstream oss;
    oss << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S");
    return oss.str();
}

// ==================== Wallet Detector Implementation ====================
WalletDetector::WalletDetector() {
#ifdef HAVE_SQLITE3
    sqlite_reader_ = std::make_unique<SQLiteWalletReader>();
#endif
    berkeley_reader_ = std::make_unique<BerkeleyDBWalletReader>();
}

WalletInfo WalletDetector::readWalletVersion(const std::string& filepath) {
    WalletInfo info;
    
    // Initialize basic information
    try {
        auto file_status = fs::status(filepath);
        info.filename = fs::path(filepath).filename().string();
        info.filepath = filepath;
        info.file_size_mb = static_cast<double>(fs::file_size(filepath)) / (1024.0 * 1024.0);
        
        // Get file modification time
        auto mtime = fs::last_write_time(filepath);
        auto time_t_mtime = std::chrono::system_clock::to_time_t(
            std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                mtime - fs::file_time_type::clock::now() + 
                std::chrono::system_clock::now()));
        
        std::tm tm_buf;
#ifdef _WIN32
        localtime_s(&tm_buf, &time_t_mtime);
#else
        localtime_r(&time_t_mtime, &tm_buf);
#endif
        
        info.file_modify_year = tm_buf.tm_year + 1900;
        
        std::ostringstream time_oss;
        time_oss << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S");
        info.file_modify_time = time_oss.str();
        
    } catch (const std::exception& e) {
        Logger::debug("WalletDetector", std::string("Failed to get file information: ") + e.what());
    }
    
    // 1) Try SQLite format
#ifdef HAVE_SQLITE3
    if (sqlite_reader_ && SQLiteWalletReader::isSqliteFile(filepath)) {
        try {
            auto ver = sqlite_reader_->readVersion(filepath);
            if (ver.has_value()) {
                populateWalletInfo(info, ver.value(), true);
                return info;
            }
        } catch (const WalletReadError& e) {
            Logger::warning("WalletDetector", 
                          std::string("SQLite read failed, try other methods: ") + e.what());
        }
    }
#endif
    
    // 2) Try Berkeley DB format
    try {
        auto ver = berkeley_reader_->readVersion(filepath);
        if (ver.has_value()) {
            populateWalletInfo(info, ver.value(), false);
            return info;
        }
    } catch (const WalletReadError& e) {
        // Silently ignore read failure
    }
    
    // 3) Fallback brute force search (only for small/medium files)
    try {
        auto file_size = fs::file_size(filepath);
        if (file_size <= Config::LARGE_FILE_THRESHOLD) {
            fallbackSearch(filepath, info);
        }
    } catch (...) {}
    
    return info;
}

void WalletDetector::populateWalletInfo(WalletInfo& info, int version, bool is_sqlite) {
    info.wallet_version = version;
    info.is_wallet_file = true;
    info.estimated_year = estimateYearFromVersion(version);
    
    if (info.file_modify_year.has_value()) {
        info.combined_year_estimate = combineYearEstimates(
            info.estimated_year.value_or(""), info.file_modify_year);
    }
    
    // Detect encryption status
    if (is_sqlite) {
#ifdef HAVE_SQLITE3
        if (sqlite_reader_ && sqlite_reader_->checkEncrypted(info.filepath)) {
            info.encryption_status = "Encrypted";
        }
        info.addresses = sqlite_reader_->extractAddresses(info.filepath);
#endif
    } else {
        if (berkeley_reader_->checkEncrypted(info.filepath)) {
            info.encryption_status = "Encrypted";
        }
        auto agent = berkeley_reader_->extractClientUserAgent(info.filepath);
        if (agent.has_value()) {
            info.client_user_agent = agent;
        }
        info.addresses = berkeley_reader_->extractAddresses(info.filepath);
    }
}

void WalletDetector::fallbackSearch(const std::string& filepath, WalletInfo& info) {
    try {
        std::ifstream file(filepath, std::ios::binary);
        if (!file.is_open()) return;
        
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)),
                                 std::istreambuf_iterator<char>());
        
        auto check_marker = [&data](const std::vector<uint8_t>& marker) -> bool {
            return std::search(data.begin(), data.end(),
                              marker.begin(), marker.end()) != data.end();
        };
        
        if (check_marker(Constants::WALLET_VERSION_MARKER) || 
            check_marker(Constants::WALLET_VERSION_MARKER_ALT)) {
            
            info.is_wallet_file = true;
            
            if (check_marker(Constants::ENCRYPTION_MARKER) || 
                check_marker(Constants::ENCRYPTION_MARKER_ALT)) {
                info.encryption_status = "Encrypted";
            }
            
            // Extract User Agent
            if (check_marker(Constants::CLIENT_USER_AGENT_MARKER)) {
                auto it = std::search(data.begin(), data.end(),
                                     Constants::CLIENT_USER_AGENT_MARKER.begin(),
                                     Constants::CLIENT_USER_AGENT_MARKER.end());
                if (it != data.end()) {
                    size_t idx = std::distance(data.begin(), it);
                    auto null_it = std::find(data.begin() + idx, data.end(), '\0');
                    if (null_it != data.end()) {
                        try {
                            info.client_user_agent = std::string(
                                reinterpret_cast<const char*>(&data[idx]),
                                std::distance(it, null_it));
                        } catch (...) {}
                    }
                }
            }
            
            BerkeleyDBWalletReader reader;
            auto ver = reader.searchVersionInBytes(data);
            if (ver.has_value()) {
                info.wallet_version = ver;
                info.estimated_year = estimateYearFromVersion(ver.value());
                if (info.file_modify_year.has_value()) {
                    info.combined_year_estimate = combineYearEstimates(
                        info.estimated_year.value_or(""), info.file_modify_year);
                }
            }
        }
        
    } catch (const std::exception& e) {
        Logger::debug("WalletDetector", std::string("Fallback search failed: ") + e.what());
    }
}

// ==================== File Scanning ====================

// Helper function to validate and sanitize file path
static bool isValidPath(const fs::path& path) {
    try {
        // Check if path exists
        if (!fs::exists(path)) {
            Logger::warning("scanDatFiles", "Path does not exist: " + path.string());
            return false;
        }
        
        // Check for path traversal attempts (basic check)
        std::string canonical = fs::canonical(path).string();
        if (canonical.find("..") != std::string::npos) {
            Logger::warning("scanDatFiles", "Suspicious path detected: " + path.string());
            return false;
        }
        
        return true;
    } catch (const std::exception& e) {
        Logger::error("scanDatFiles", std::string("Path validation failed: ") + e.what());
        return false;
    }
}

std::vector<std::string> scanDatFiles(const std::string& target) {
    std::vector<std::string> dat_files;
    
    try {
        fs::path target_path(target);
        
        // Validate path
        if (!isValidPath(target_path)) {
            Logger::error("scanDatFiles", "Invalid path: " + target);
            return dat_files;
        }
        
        if (fs::is_regular_file(target_path)) {
            if (target_path.extension().string() == ".dat") {
                dat_files.push_back(fs::canonical(target_path).string());
            } else {
                Logger::warning("scanDatFiles", 
                    "File is not a .dat file: " + target_path.string());
            }
        } else if (fs::is_directory(target_path)) {
            Logger::info("scanDatFiles", "Scanning directory: " + target_path.string());
            
            for (const auto& entry : fs::recursive_directory_iterator(target_path, 
                    fs::directory_options::skip_permission_denied | 
                    fs::directory_options::follow_directory_symlink)) {
                try {
                    if (entry.is_regular_file() && 
                        entry.path().extension().string() == ".dat") {
                        // Use canonical path to avoid duplicates
                        std::string canonical_path = fs::canonical(entry.path()).string();
                        dat_files.push_back(canonical_path);
                    }
                } catch (const std::exception& e) {
                    Logger::debug("scanDatFiles", 
                        std::string("Skipping inaccessible file: ") + e.what());
                }
            }
        } else {
            Logger::warning("scanDatFiles", "Target is neither file nor directory: " + target);
        }
        
        Logger::info("scanDatFiles", 
            "Found " + std::to_string(dat_files.size()) + " wallet files");
        
    } catch (const std::exception& e) {
        Logger::error("scanDatFiles", std::string("Scan files failed: ") + e.what());
    }
    
    return dat_files;
}

// ==================== Progress Bar Implementation ====================
ProgressBar::ProgressBar(int total, const std::string& desc, int width)
    : total_(total), desc_(desc), width_(width), current_(0) {
    start_time_ = std::chrono::steady_clock::now();
}

void ProgressBar::update(int n) {
    current_ += n;
    display();
}

void ProgressBar::display() {
    if (total_ == 0) return;
    
    double percentage = static_cast<double>(current_) / total_;
    int filled = static_cast<int>(width_ * percentage);
    
    std::string bar(filled, '█');
    bar.append(width_ - filled, '░');
    
    auto elapsed = std::chrono::steady_clock::now() - start_time_;
    double elapsed_sec = std::chrono::duration<double>(elapsed).count();
    
    double eta = 0;
    if (current_ > 0) {
        eta = elapsed_sec / current_ * (total_ - current_);
    }
    
    std::ostringstream oss;
    oss << "\r" << desc_ << ": [" << bar << "] " 
        << current_ << "/" << total_ 
        << " (" << std::fixed << std::setprecision(1) << percentage * 100 << "%)"
        << " ETA: " << std::fixed << std::setprecision(1) << eta << "s";
    
    std::cout << oss.str() << std::flush;
}

void ProgressBar::finish() {
    current_ = total_;
    display();
    std::cout << std::endl;
}

// ==================== Async Processing ====================
std::future<WalletInfo> processWalletAsync(const std::string& filepath, 
                                          WalletDetector& detector) {
    return std::async(std::launch::async, [&detector, filepath]() {
        return detector.readWalletVersion(filepath);
    });
}

std::vector<WalletInfo> batchProcessAsync(const std::vector<std::string>& filepaths) {
    WalletDetector detector;
    std::vector<std::future<WalletInfo>> futures;
    
    for (const auto& filepath : filepaths) {
        futures.push_back(processWalletAsync(filepath, detector));
    }
    
    std::vector<WalletInfo> results;
    for (size_t i = 0; i < futures.size(); ++i) {
        try {
            results.push_back(futures[i].get());
        } catch (const std::exception& e) {
            Logger::error("batchProcessAsync", 
                         std::string("Processing file ") + filepaths[i] + " error occurred: " + e.what());
        }
    }
    
    return results;
}

// ==================== Display Functions ====================
void displayResults(const std::vector<WalletInfo>& results) {
    for (size_t i = 0; i < results.size(); ++i) {
        const auto& info = results[i];
        
        safePrintLine("\n[" + std::to_string(i + 1) + "/" + 
                     std::to_string(results.size()) + "] [*] Checking: " + info.filename);
        safePrintLine("  [SIZE] File size: " + formatFileSize(info.file_size_mb));
        
        if (info.wallet_version.has_value()) {
            safePrintLine("  [VER] Wallet version: " + std::to_string(info.wallet_version.value()));
            safePrintLine("  [OK] Confirmed as Bitcoin wallet file");
            
            std::string client_ver_str = formatClientVersion(info.wallet_version.value());
            
            if (!client_ver_str.empty()) {
                safePrintLine("  [YEAR] Client version: " + client_ver_str);
            }
            
            if (!info.file_modify_time.empty()) {
                safePrintLine("  [TIME] File modification time: " + info.file_modify_time);
            }
            
            if (!info.addresses.empty()) {
                safePrintLine("  [ADDR] Number of wallet addresses: " + 
                             std::to_string(info.addresses.size()));
                
                size_t display_count = std::min(
                    info.addresses.size(), 
                    static_cast<size_t>(Config::MAX_DISPLAY_ADDRESSES));
                
                for (size_t j = 0; j < display_count; ++j) {
                    safePrintLine("         " + std::to_string(j + 1) + ". " + 
                                 info.addresses[j]);
                }
                
                if (info.addresses.size() > Config::MAX_DISPLAY_ADDRESSES) {
                    safePrintLine("         ... and " + 
                                 std::to_string(info.addresses.size() - 
                                               Config::MAX_DISPLAY_ADDRESSES) + " more addresses");
                }
            } else {
                safePrintLine("  [ADDR] Wallet address: Not detected");
            }
            
            safePrintLine("  [LOCK] Encryption Status: " + info.encryption_status);
            
            if (info.client_user_agent.has_value()) {
                safePrintLine("  [CLIENT] Client: " + info.client_user_agent.value());
            }
        } else {
            if (info.is_wallet_file) {
                safePrintLine("  [WARN] Wallet marker detected but version cannot be parsed");
            } else {
                safePrintLine("  [WARN] May not be a Bitcoin wallet file");
            }
        }
        
        if (info.error_message.has_value()) {
            safePrintLine("  [ERROR] " + info.error_message.value());
        }
        
        safePrintLine(std::string(80, '-'));
    }
}

void displaySummary(const std::vector<WalletInfo>& results) {
    if (results.empty()) return;
    
    size_t wallet_count = results.size();
    size_t encrypted_count = 0;
    size_t total_addresses = 0;
    
    for (const auto& r : results) {
        if (r.encryption_status == "Encrypted") {
            encrypted_count++;
        }
        total_addresses += r.addresses.size();
    }
    
    safePrintLine("\n" + std::string(80, '='));
    safePrintLine("Statistics Summary");
    safePrintLine(std::string(80, '='));
    safePrintLine("Number of wallet files: " + std::to_string(wallet_count));
    safePrintLine("Encrypted wallets: " + std::to_string(encrypted_count));
    safePrintLine("Unencrypted wallets: " + std::to_string(wallet_count - encrypted_count));
    safePrintLine("Total number of addresses: " + std::to_string(total_addresses));
    safePrintLine(std::string(80, '='));
}

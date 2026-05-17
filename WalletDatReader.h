// WalletDatReader.h - Main header file
#ifndef WALLET_DAT_READER_H
#define WALLET_DAT_READER_H

#include <string>
#include <vector>
#include <map>
#include <set>
#include <memory>
#include <optional>
#include <functional>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <atomic>

namespace fs = std::filesystem;

// ==================== Configuration Management ====================
struct Config {
    // File size thresholds
    static constexpr size_t LARGE_FILE_THRESHOLD = 100 * 1024 * 1024;  // 100 MB
    static constexpr size_t CHUNK_SIZE = 10 * 1024 * 1024;             // 10 MB
    static constexpr size_t OVERLAP_SIZE = 256;
    
    // Query limits
    static constexpr int SQLITE_QUERY_LIMIT = 200;
    static constexpr int ADDRESS_EXTRACT_LIMIT = 5000;
    
    // Version range
    static constexpr int MIN_WALLET_VERSION = 40000;
    static constexpr int MAX_WALLET_VERSION = 999999;
    static constexpr int MIN_VALID_VERSION = 1000;
    
    // Output configuration
    static constexpr int MAX_DISPLAY_ADDRESSES = 5;
    
    // Log level
    enum class LogLevel {
        DEBUG,
        INFO,
        WARNING,
        ERROR
    };
    
    static LogLevel log_level;
    static std::string log_file;
};

// ==================== Data Model ====================
struct WalletInfo {
    std::string filename;
    std::string filepath;
    double file_size_mb;
    bool is_wallet_file = false;
    std::optional<int> wallet_version;
    std::string encryption_status = "Unencrypted";
    std::optional<int> file_modify_year;
    std::string file_modify_time;
    std::optional<std::string> estimated_year;
    std::optional<std::string> combined_year_estimate;
    std::optional<std::string> client_user_agent;
    std::vector<std::string> addresses;
    std::optional<std::string> error_message;
    
    // Convert to JSON object (requires nlohmann/json)
    // Will be handled in implementation file
};

// ==================== Custom Exception Classes ====================
class WalletReadError : public std::exception {
public:
    explicit WalletReadError(const std::string& message, 
                           const std::exception* original_error = nullptr);
    const char* what() const noexcept override;
    const std::exception* getOriginalError() const;
    
private:
    std::string message_;
    std::unique_ptr<std::exception> original_error_;
};

class FileNotExistsError : public WalletReadError {
public:
    explicit FileNotExistsError(const std::string& filepath);
};

class InvalidWalletFormatError : public WalletReadError {
public:
    explicit InvalidWalletFormatError(const std::string& message);
};

class SerializationError : public WalletReadError {
public:
    explicit SerializationError(const std::string& message);
};

class ExportError : public WalletReadError {
public:
    explicit ExportError(const std::string& message);
};

// ==================== Logging System ====================
class Logger {
public:
    static void setup(Config::LogLevel level, const std::string& log_file = "");
    static void debug(const std::string& module_name, const std::string& message);
    static void info(const std::string& module_name, const std::string& message);
    static void warning(const std::string& module_name, const std::string& message);
    static void error(const std::string& module_name, const std::string& message);
    
private:
    static void log(Config::LogLevel level, const std::string& module_name, 
                   const std::string& message);
    static std::string levelToString(Config::LogLevel level);
    static std::string getCurrentTimestamp();
    
    static Config::LogLevel current_level_;
    static std::string log_file_;
    static std::mutex log_mutex_;
};

// ==================== SQLite Wallet Reader ====================
#ifdef HAVE_SQLITE3
#include <sqlite3.h>

class SQLiteWalletReader {
public:
    SQLiteWalletReader();
    ~SQLiteWalletReader();
    
    static bool isSqliteFile(const std::string& path);
    std::optional<int> readVersion(const std::string& path);
    bool checkEncrypted(const std::string& path);
    std::vector<std::string> extractAddresses(const std::string& path);
    
private:
    struct SqliteConnectionDeleter {
        void operator()(sqlite3* conn) const {
            if (conn) sqlite3_close(conn);
        }
    };
    
    using SqliteConnPtr = std::unique_ptr<sqlite3, SqliteConnectionDeleter>;
    
    SqliteConnPtr getConnection(const std::string& path);
    std::optional<int> parseValue(const std::string& value);
    bool isValidIdentifier(const std::string& name);
    std::string quoteIdentifier(const std::string& name);
};
#endif

// ==================== Berkeley DB Wallet Reader ====================
class BerkeleyDBWalletReader {
public:
    static bool isBerkeleyDBFile(const std::string& path);
    std::optional<int> readVersion(const std::string& path);
    bool checkEncrypted(const std::string& path);
    std::optional<std::string> extractClientUserAgent(const std::string& path);
    std::vector<std::string> extractAddresses(const std::string& path);
    std::optional<int> searchVersionInBytes(const std::vector<uint8_t>& data);  // Changed to public method
    
private:
    std::optional<int> searchVersionInMmap(const uint8_t* data, size_t size);
    std::optional<int> searchVersionChunked(const std::string& path);
    
    struct CompactSize {
        std::optional<size_t> length;
        size_t offset;
    };
    
    CompactSize parseCompactSize(const std::vector<uint8_t>& data, size_t offset);
};

// ==================== Wallet Detector ====================
class WalletDetector {
public:
    WalletDetector();
    WalletInfo readWalletVersion(const std::string& filepath);
    
private:
#ifdef HAVE_SQLITE3
    std::unique_ptr<SQLiteWalletReader> sqlite_reader_;
#endif
    std::unique_ptr<BerkeleyDBWalletReader> berkeley_reader_;
    
    void populateWalletInfo(WalletInfo& info, int version, bool is_sqlite);
    void fallbackSearch(const std::string& filepath, WalletInfo& info);
};

// ==================== File Scanning ====================
std::vector<std::string> scanDatFiles(const std::string& target);

// ==================== Export Functionality ====================
class ResultExporter {
public:
    static void exportJSON(const std::vector<WalletInfo>& results, 
                          const std::string& output_file);
    static void exportCSV(const std::vector<WalletInfo>& results, 
                         const std::string& output_file);
    static void exportResults(const std::vector<WalletInfo>& results,
                             const std::string& output_dir = ".",
                             const std::vector<std::string>& formats = {"json"});
};

// ==================== Progress Bar ====================
class ProgressBar {
public:
    ProgressBar(int total, const std::string& desc = "Progress", int width = 40);
    void update(int n = 1);
    void finish();
    
private:
    void display();
    
    int total_;
    std::string desc_;
    int width_;
    std::atomic<int> current_;
    std::chrono::steady_clock::time_point start_time_;
};

// ==================== Async Processing ====================
#include <future>

std::future<WalletInfo> processWalletAsync(const std::string& filepath, 
                                          WalletDetector& detector);
std::vector<WalletInfo> batchProcessAsync(const std::vector<std::string>& filepaths);

// ==================== Helper Functions ====================
void safePrint(const std::string& message);
void safePrintLine(const std::string& message = "");
std::string formatFileSize(double size_mb);
std::string getCurrentTimestamp();

// ==================== Display Functions ====================
void displayResults(const std::vector<WalletInfo>& results);
void displaySummary(const std::vector<WalletInfo>& results);

#endif // WALLET_DAT_READER_H

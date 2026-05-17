// Exporter.cpp - Export functionality implementation
#include "WalletDatReader.h"
#include <fstream>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

// Helper function: escape string for JSON
static std::string escapeJsonString(const std::string& input) {
    std::string output;
    output.reserve(input.size() + 10);
    
    for (char c : input) {
        switch (c) {
            case '"':  output += "\\\""; break;
            case '\\': output += "\\\\"; break;
            case '\b': output += "\\b"; break;
            case '\f': output += "\\f"; break;
            case '\n': output += "\\n"; break;
            case '\r': output += "\\r"; break;
            case '\t': output += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    // Control characters: escape as \u00XX
                    std::ostringstream oss;
                    oss << "\\u" << std::hex << std::setfill('0') << std::setw(4) 
                        << static_cast<int>(static_cast<unsigned char>(c));
                    output += oss.str();
                } else {
                    output += c;
                }
        }
    }
    
    return output;
}

// JSON export (simplified version, no third-party library dependency)
void ResultExporter::exportJSON(const std::vector<WalletInfo>& results, 
                               const std::string& output_file) {
    try {
        std::ofstream file(output_file, std::ios::out);
        if (!file.is_open()) {
            throw ExportError("Cannot open file: " + output_file);
        }
        
        file << "[\n";
        
        for (size_t i = 0; i < results.size(); ++i) {
            const auto& info = results[i];
            
            file << "  {\n";
            file << "    \"filename\": \"" << escapeJsonString(info.filename) << "\",\n";
            file << "    \"filepath\": \"" << escapeJsonString(info.filepath) << "\",\n";
            file << "    \"file_size_mb\": " << std::fixed << std::setprecision(2) 
                 << info.file_size_mb << ",\n";
            file << "    \"is_wallet_file\": " << (info.is_wallet_file ? "true" : "false") << ",\n";
            
            if (info.wallet_version.has_value()) {
                file << "    \"wallet_version\": " << info.wallet_version.value() << ",\n";
            } else {
                file << "    \"wallet_version\": null,\n";
            }
            
            file << "    \"encryption_status\": \"" << escapeJsonString(info.encryption_status) << "\",\n";
            
            if (info.file_modify_year.has_value()) {
                file << "    \"file_modify_year\": " << info.file_modify_year.value() << ",\n";
            } else {
                file << "    \"file_modify_year\": null,\n";
            }
            
            file << "    \"file_modify_time\": \"" << escapeJsonString(info.file_modify_time) << "\",\n";
            
            if (info.estimated_year.has_value()) {
                file << "    \"estimated_year\": \"" << escapeJsonString(info.estimated_year.value()) << "\",\n";
            } else {
                file << "    \"estimated_year\": null,\n";
            }
            
            if (info.combined_year_estimate.has_value()) {
                file << "    \"combined_year_estimate\": \"" 
                     << escapeJsonString(info.combined_year_estimate.value()) << "\",\n";
            } else {
                file << "    \"combined_year_estimate\": null,\n";
            }
            
            if (info.client_user_agent.has_value()) {
                file << "    \"client_user_agent\": \"" << escapeJsonString(info.client_user_agent.value()) << "\",\n";
            } else {
                file << "    \"client_user_agent\": null,\n";
            }
            
            file << "    \"addresses\": [";
            for (size_t j = 0; j < info.addresses.size(); ++j) {
                file << "\"" << escapeJsonString(info.addresses[j]) << "\"";
                if (j < info.addresses.size() - 1) file << ", ";
            }
            file << "],\n";
            
            if (info.error_message.has_value()) {
                file << "    \"error_message\": \"" << escapeJsonString(info.error_message.value()) << "\"\n";
            } else {
                file << "    \"error_message\": null\n";
            }
            
            file << "  }";
            if (i < results.size() - 1) file << ",";
            file << "\n";
        }
        
        file << "]\n";
        file.close();
        
        Logger::info("ResultExporter", "JSON export successful: " + output_file);
        
    } catch (const ExportError&) {
        throw;
    } catch (const std::exception& e) {
        throw ExportError(std::string("JSON export failed: ") + e.what());
    }
}

// CSV export
void ResultExporter::exportCSV(const std::vector<WalletInfo>& results, 
                              const std::string& output_file) {
    try {
        std::ofstream file(output_file, std::ios::out);
        if (!file.is_open()) {
            throw ExportError("Cannot open file: " + output_file);
        }
        
        // UTF-8 BOM for Excel compatibility
        file << "\xEF\xBB\xBF";
        
        // Header
        file << "Filename,Path,File size(MB),Is Wallet,Version Number,"
             << "Encryption Status,Modification Year,Modification Time,Estimated Version,"
             << "Client,Address Count,Address List,Error Message\n";
        
        // Data rows
        for (const auto& info : results) {
            // Helper function: escape CSV field
            auto escape_csv = [](const std::string& field) -> std::string {
                if (field.find(',') != std::string::npos || 
                    field.find('"') != std::string::npos ||
                    field.find('\n') != std::string::npos) {
                    std::string escaped = field;
                    size_t pos = 0;
                    while ((pos = escaped.find('"', pos)) != std::string::npos) {
                        escaped.replace(pos, 1, "\"\"");
                        pos += 2;
                    }
                    return "\"" + escaped + "\"";
                }
                return field;
            };
            
            file << escape_csv(info.filename) << ",";
            file << escape_csv(info.filepath) << ",";
            file << std::fixed << std::setprecision(2) << info.file_size_mb << ",";
            file << (info.is_wallet_file ? "是" : "否") << ",";
            
            if (info.wallet_version.has_value()) {
                file << info.wallet_version.value();
            }
            file << ",";
            
            file << escape_csv(info.encryption_status) << ",";
            
            if (info.file_modify_year.has_value()) {
                file << info.file_modify_year.value();
            }
            file << ",";
            
            file << escape_csv(info.file_modify_time) << ",";
            
            if (info.estimated_year.has_value()) {
                file << escape_csv(info.estimated_year.value());
            }
            file << ",";
            
            if (info.client_user_agent.has_value()) {
                file << escape_csv(info.client_user_agent.value());
            }
            file << ",";
            
            file << info.addresses.size() << ",";
            
            // Save up to 10 addresses
            std::string addresses_str;
            size_t addr_count = std::min(info.addresses.size(), static_cast<size_t>(10));
            for (size_t i = 0; i < addr_count; ++i) {
                if (i > 0) addresses_str += ";";
                addresses_str += info.addresses[i];
            }
            file << escape_csv(addresses_str) << ",";
            
            if (info.error_message.has_value()) {
                file << escape_csv(info.error_message.value());
            }
            
            file << "\n";
        }
        
        file.close();
        Logger::info("ResultExporter", "CSV export successful: " + output_file);
        
    } catch (const ExportError&) {
        throw;
    } catch (const std::exception& e) {
        throw ExportError(std::string("CSV export failed: ") + e.what());
    }
}

void ResultExporter::exportResults(const std::vector<WalletInfo>& results,
                                  const std::string& output_dir,
                                  const std::vector<std::string>& formats) {
    try {
        fs::create_directories(output_dir);
        
        // Generate timestamp
        auto now = std::chrono::system_clock::now();
        auto time_t_now = std::chrono::system_clock::to_time_t(now);
        std::tm tm_buf;
#ifdef _WIN32
        localtime_s(&tm_buf, &time_t_now);
#else
        localtime_r(&time_t_now, &tm_buf);
#endif
        
        std::ostringstream timestamp_oss;
        timestamp_oss << std::put_time(&tm_buf, "%Y%m%d_%H%M%S");
        std::string timestamp = timestamp_oss.str();
        
        for (const auto& fmt : formats) {
            if (fmt == "json") {
                std::string output_file = output_dir + "/wallet_report_" + timestamp + ".json";
                exportJSON(results, output_file);
            } else if (fmt == "csv") {
                std::string output_file = output_dir + "/wallet_report_" + timestamp + ".csv";
                exportCSV(results, output_file);
            } else {
                Logger::warning("ResultExporter", "Unsupported export format: " + fmt);
            }
        }
        
    } catch (const ExportError&) {
        throw;
    } catch (const std::exception& e) {
        throw ExportError(std::string("Export failed: ") + e.what());
    }
}

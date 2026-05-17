// main.cpp - Main program entry point
#include "WalletDatReader.h"
#include <iostream>
#include <string>
#include <vector>
#include <algorithm>
#include <filesystem>

#ifdef _WIN32
    #include <windows.h>
#endif

namespace fs = std::filesystem;

void printUsage(const char* program_name) {
    std::cout << "Usage: " << program_name << " [options] [target_path]\n\n"
              << "Bitcoin Wallet Version Detection Tool (C++ Professional Edition)\n\n"
              << "Arguments:\n"
              << "  target_path       File or directory to scan (default: current directory)\n\n"
              << "Options:\n"
              << "  --export <format> Export format (json, csv, both)\n"
              << "  --output <dir>    Output directory (default: current directory)\n"
              << "  --debug           Enable debug logging\n"
              << "  --log-file <file> Log file path\n"
              << "  --async           Enable async processing mode\n"
              << "  --help            Show this help message\n\n"
              << "Examples:\n"
              << "  " << program_name << "                          # Scan current directory\n"
              << "  " << program_name << " /path/to/wallets         # Scan specified directory\n"
              << "  " << program_name << " wallet.dat               # Scan single file\n"
              << "  " << program_name << " --export json --output ./reports  # Export to JSON\n"
              << "  " << program_name << " --export both             # Export to JSON and CSV\n"
              << "  " << program_name << " --debug                   # Enable debug mode\n";
}

int main(int argc, char* argv[]) {
#ifdef _WIN32
    // Set Windows console to UTF-8 encoding for proper character display
    SetConsoleOutputCP(CP_UTF8);
    setvbuf(stdout, nullptr, _IOFBF, 1024);  // Enable buffer to improve performance
#endif
    
    // Parse command line arguments
    std::string target = ".";
    std::string export_format = "";
    std::string output_dir = ".";
    bool debug_mode = false;
    std::string log_file = "";
    bool async_mode = false;
    
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        
        if (arg == "--help" || arg == "-h") {
            printUsage(argv[0]);
            return 0;
        } else if (arg == "--debug") {
            debug_mode = true;
        } else if (arg == "--async") {
            async_mode = true;
        } else if (arg == "--export" && i + 1 < argc) {
            export_format = argv[++i];
        } else if (arg == "--output" && i + 1 < argc) {
            output_dir = argv[++i];
        } else if (arg == "--log-file" && i + 1 < argc) {
            log_file = argv[++i];
        } else if (arg[0] != '-') {
            target = arg;
        } else {
            std::cerr << "Unknown option: " << arg << std::endl;
            printUsage(argv[0]);
            return 1;
        }
    }
    
    // Configure logging
    Config::LogLevel log_level = debug_mode ? Config::LogLevel::DEBUG : Config::LogLevel::INFO;
    Logger::setup(log_level, log_file);
    
    safePrintLine("[>] Bitcoin Wallet Version Detection Tool Started (C++ Professional Edition)");
    safePrintLine("[i] Supported formats: SQLite, Berkeley DB");
    safePrintLine("[i] Only process .dat format wallet backup files\n");
    
    // Scan files
    auto dat_files = scanDatFiles(target);
    
    if (dat_files.empty()) {
        safePrintLine("[X] No .dat files found in " + target);
#ifdef _WIN32
        system("pause");
#endif
        return 1;
    }
    
    safePrintLine("[OK] Found " + std::to_string(dat_files.size()) + " .dat file(s)\n");
    safePrintLine(std::string(80, '-'));
    
    // Process files
    std::vector<WalletInfo> results;
    
    if (async_mode && dat_files.size() > 1) {
        // Async mode
        safePrintLine("[*] Processing in async mode...\n");
        results = batchProcessAsync(dat_files);
    } else {
        // Sync mode
        WalletDetector detector;
        
        for (const auto& filepath : dat_files) {
            try {
                WalletInfo info = detector.readWalletVersion(filepath);
                results.push_back(info);
            } catch (const std::exception& e) {
                Logger::error("main", std::string("Error processing file ") + filepath + ": " + e.what());
                
                WalletInfo info;
                info.filename = fs::path(filepath).filename().string();
                info.filepath = filepath;
                try {
                    info.file_size_mb = static_cast<double>(fs::file_size(filepath)) / 
                                       (1024.0 * 1024.0);
                } catch (...) {
                    info.file_size_mb = 0;
                }
                info.error_message = e.what();
                results.push_back(info);
            }
        }
    }
    
    // Display results
    displayResults(results);
    
    // Display summary
    displaySummary(results);
    
    // Export results
    if (!export_format.empty()) {
        std::vector<std::string> formats;
        
        if (export_format == "json" || export_format == "both") {
            formats.push_back("json");
        }
        if (export_format == "csv" || export_format == "both") {
            formats.push_back("csv");
        }
        
        try {
            ResultExporter::exportResults(results, output_dir, formats);
            safePrintLine("\n[OK] Results exported to: " + output_dir);
        } catch (const ExportError& e) {
            safePrintLine("\n[ERROR] Export failed: " + std::string(e.what()));
        }
    }
    
    safePrintLine("\n[DONE] Program execution completed!");
    
#ifdef _WIN32
    safePrintLine("\n[*] Press any key to exit...");
    system("pause");
#endif
    
    return 0;
}

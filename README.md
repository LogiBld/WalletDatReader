# Bitcoin Wallet Version Detector

A high-performance C++ tool for analyzing Bitcoin `wallet.dat` files, identifying internal version numbers and corresponding Bitcoin Core versions.

## Features

- **Dual Format Support**: Automatically detects and parses SQLite and Berkeley DB format wallet files
- **Address Extraction**: Extracts Legacy, P2SH, Bech32, and Taproot Bitcoin addresses
- **Encryption Detection**: Determines whether wallets are encrypted
- **Async Processing**: Multi-file parallel processing using `std::async`
- **Export Support**: JSON and CSV format output
- **Progress Display**: Real-time scanning progress and ETA
- **Cross-Platform**: Windows, Linux, and macOS support

## Build Instructions

### Windows (Visual Studio 2022)

**Option 1: CMake GUI**
```bash
mkdir build
cd build
cmake .. -G "Visual Studio 17 2022" -A x64
```
Then open `build\WalletDatReader.sln` in Visual Studio and build.

**Option 2: Command Line**
```bash
mkdir build
cd build
cmake .. -G "Visual Studio 17 2022" -A x64
cmake --build . --config Release
```

### Windows (MSYS2)
```bash
pacman -S mingw-w64-x86_64-cmake mingw-w64-x86_64-gcc
mkdir build && cd build
cmake .. -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
make -j8
```

### Linux
```bash
sudo apt-get install build-essential cmake libsqlite3-dev  # Debian/Ubuntu
# or
sudo yum install gcc-c++ cmake sqlite-devel  # RHEL/CentOS

mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

### macOS
```bash
brew install cmake sqlite
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(sysctl -n hw.ncpu)
```

## Usage

```bash
./WalletDatReader [options] [target_path]
```

### Options

- `--export <format>`  Export format (json, csv, both)
- `--output <dir>`     Output directory (default: current directory)
- `--debug`            Enable debug logging
- `--log-file <file>`  Log file path
- `--async`            Enable async processing mode
- `--help`             Show help message

### Examples

```bash
./WalletDatReader                          # Scan current directory
./WalletDatReader /path/to/wallets         # Scan specified directory
./WalletDatReader wallet.dat               # Scan single file
./WalletDatReader --export json --output ./reports  # Export to JSON
./WalletDatReader --export both             # Export to JSON and CSV
./WalletDatReader --debug                   # Enable debug mode
```

## Output Example

```
[>] Bitcoin Wallet Version Detection Tool Started (C++ Professional Edition)
[i] Supported formats: SQLite, Berkeley DB
[i] Only process .dat format wallet backup files

[OK] Found 1 .dat file(s)
--------------------------------------------------------------------------------

[1/1] [*] Checking: wallet1.dat
  [SIZE] File size: 2.45 MB
  [VER] Wallet version: 169900
  [OK] Confirmed as Bitcoin wallet file
  [YEAR] Client version: Bitcoin Core v0.16
  [TIME] File modification time: 2023-05-15 14:30:22
  [ADDR] Number of wallet addresses: 12
         1. 1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa
         2. 3J98t1WpEZ73CNmYviecrnyiWrnqRhWNLy
         ... and 10 more addresses
  [LOCK] Encryption Status: Not encrypted

================================================================================
Statistics Summary
================================================================================
Number of wallet files: 1
Encrypted wallets: 0
Unencrypted wallets: 1
Total number of addresses: 12
================================================================================

[DONE] Program execution completed!
```

## Technical Details

### Supported Formats

- **SQLite**: Modern Bitcoin Core wallets (v0.21+)
- **Berkeley DB**: Legacy Bitcoin Core wallets (v0.20 and earlier)

### Address Types

- Legacy (1xxx)
- P2SH (3xxx)
- Bech32 (bc1q...)
- Taproot (bc1p...)

### Performance Optimizations

- Memory mapping (mmap) for large file reading
- Chunked reading for files exceeding 100MB
- Parallel processing for multiple files
- Regex-based address extraction

## Dependencies

- C++17 compiler (GCC 7+, Clang 5+, MSVC 2017+)
- CMake 3.15+
- SQLite3 (optional, for SQLite wallet support)
- Threading library

## License

This project is provided as-is for educational and research purposes.

## Disclaimer

This tool only reads wallet files and does not modify any data. It is designed for digital forensics and security auditing purposes only.

## Support

If you find this tool helpful, consider supporting the project:

**BTC**: `bc1qkml7t6mac4q5f77a7xhe8vxas7l4wsvfzs9385`

Every donation helps maintain and improve this project. Thank you for your support! ❤️

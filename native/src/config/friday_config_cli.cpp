#include <filesystem>
#include <iostream>

#include "friday/config/config_manager.hpp"

int main(int argc, char** argv) {
  const std::filesystem::path source_jsonl =
      (argc >= 2) ? argv[1] : "config/source/friday_config.jsonl";
  const std::filesystem::path output_hbin =
      (argc >= 3) ? argv[2] : "config/runtime/friday.hbin";

  auto res = friday::config::ConfigManager::CompileJsonlToHbin(source_jsonl, output_hbin);
  if (!res.ok()) {
    std::cerr << "FRIDAY config compile failed [" << friday::core::ToString(res.status.code)
              << "]: " << res.status.message << "\n";
    return 1;
  }

  friday::config::ConfigManager mgr;
  auto load_st = mgr.LoadFromHbin(output_hbin);
  if (!load_st.ok()) {
    std::cerr << "FRIDAY config verify failed: " << load_st.message << "\n";
    return 2;
  }

  const auto st = mgr.GetStatus();
  const auto& cfg = res.value.config;
  std::cout << "FRIDAY Config Compiled & Verified:\n"
            << "  output=" << output_hbin.string() << "\n"
            << "  size_bytes=" << res.value.file_size_bytes << "\n"
            << "  schema_version=" << cfg.schema_version << "\n"
            << "  version=" << cfg.version << "\n"
            << "  environment=" << cfg.environment << "\n"
            << "  sha256=" << st.config_sha256_hex << "\n";
  return 0;
}

#include <iostream>

#include "friday/database/database_manager.hpp"
#include "friday/dataset_pipeline/dataset_pipeline.hpp"

int main(int argc, char** argv) {
  const std::filesystem::path source_root =
      (argc >= 2) ? argv[1] : "DATABASE/SOURCE_DATA";
  const std::filesystem::path output_root =
      (argc >= 3) ? argv[2] : "DATABASE/CONVERSATIONAL";

  auto res = friday::dataset_pipeline::DatasetPipeline::RunFullPipeline(source_root, output_root);
  if (!res.ok()) {
    std::cerr << "Pipeline failed: " << res.status.message << "\n";
    return 1;
  }

  const auto& r = res.value;
  std::cout << "FRIDAY Dataset Pipeline Succeeded!\n"
            << "  raw_records=" << r.raw_records << "\n"
            << "  cleaned_records=" << r.cleaned_records << "\n"
            << "  duplicates_removed=" << r.duplicates_removed << "\n"
            << "  rejected_records=" << r.rejected_records << "\n"
            << "  train/val/test=" << r.train_samples << "/" << r.validation_samples << "/"
            << r.test_samples << " (leakage=" << r.leakage_conflicts_detected << ")\n"
            << "  hbin_files_written=" << r.hbin_files_written << "\n"
            << "  total_indexed_records=" << r.total_indexed_records << "\n"
            << "  verified_records=" << r.verified_records << "\n"
            << "  synthetic_records=" << r.synthetic_records << "\n";

  // Verify the generated database immediately via DatabaseManager
  friday::database::DatabaseManager db(64, 256 * 1024);
  if (auto st = db.Initialize(output_root); !st.ok()) {
    std::cerr << "DatabaseManager verification failed: " << st.message << "\n";
    return 2;
  }
  const auto stats = db.GetStats();
  std::cout << "DatabaseManager Verified: integrity=" << stats.integrity_verified
            << " files=" << stats.total_files
            << " indexed=" << stats.total_indexed_records
            << " ram_est_bytes=" << stats.estimated_ram_bytes << "\n";
  return 0;
}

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
            << "  vocab_breakdown: en=" << r.vocab_english
            << " hi=" << r.vocab_hindi
            << " hinglish=" << r.vocab_hinglish
            << " total=" << (r.vocab_english + r.vocab_hindi + r.vocab_hinglish)
            << " senses=" << r.vocab_senses
            << " lookup_keys=" << r.vocab_lookup_keys << "\n"
            << "  morphology_breakdown: en=" << r.morphology_english
            << " hi=" << r.morphology_hindi
            << " hinglish=" << r.morphology_hinglish
            << " total=" << (r.morphology_english + r.morphology_hindi + r.morphology_hinglish)
            << " irregulars=" << r.morphology_irregulars
            << " lookup_keys=" << r.morphology_lookup_keys << "\n"
            << "  grammar_breakdown: en=" << r.grammar_english
            << " hi=" << r.grammar_hindi
            << " hinglish=" << r.grammar_hinglish
            << " total=" << (r.grammar_english + r.grammar_hindi + r.grammar_hinglish)
            << " sentence_patterns=" << r.sentence_patterns_total
            << " lookup_keys=" << r.grammar_lookup_keys << "\n"
            << "  train/val/test=" << r.train_samples << "/" << r.validation_samples << "/"
            << r.test_samples << " (leakage=" << r.leakage_conflicts_detected << ")\n"
            << "  hbin_files_written=" << r.hbin_files_written << "\n"
            << "  total_indexed_records=" << r.total_indexed_records << "\n"
            << "  verified_records=" << r.verified_records << "\n"
            << "  synthetic_records=" << r.synthetic_records << "\n";
  for (const auto& rej : r.rejected_vocab_details) {
    std::cout << "  [REJECTED VOCAB] id=" << rej.word_id << " word=" << rej.original_word
              << " lang=" << rej.language << " reason=" << rej.reason << "\n";
  }
  for (const auto& rej : r.rejected_morphology_details) {
    std::cout << "  [REJECTED MORPH] id=" << rej.morph_id << " base=" << rej.base_form
              << " infl=" << rej.inflected_form << " lang=" << rej.language
              << " reason=" << rej.reason << "\n";
  }
  for (const auto& rej : r.rejected_grammar_details) {
    std::cout << "  [REJECTED GRAMMAR] id=" << rej.record_id << " item=" << rej.title_or_template
              << " lang=" << rej.language << " reason=" << rej.reason << "\n";
  }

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

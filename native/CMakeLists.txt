cmake_minimum_required(VERSION 3.22.1)
project(friday_core LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(friday_core_lib STATIC
    src/hbin/hbin_format.cpp
    src/rules/rules_manager.cpp
    src/rules/rule_enforcer.cpp
    src/audio/audio_pipeline.cpp
    src/audio/audio_ring_buffer.cpp
    src/audio/echo_controller.cpp
    src/audio/audio_output_scheduler.cpp
    src/audio/audio_session_manager.cpp
    src/voice/voice_state_machine.cpp
    src/voice/voice_coordinator.cpp
    src/stt/phoneme_inventory.cpp
    src/stt/audio_preprocessor.cpp
    src/stt/voice_activity_detector.cpp
    src/stt/mfcc_extractor.cpp
    src/stt/acoustic_model.cpp
    src/stt/hmm_decoder.cpp
    src/stt/speech_decoder.cpp
    src/stt/stt_engine.cpp
    src/tts/text_normalizer.cpp
    src/tts/grapheme_to_phoneme.cpp
    src/tts/phoneme_duration.cpp
    src/tts/pitch_generator.cpp
    src/tts/excitation_generator.cpp
    src/tts/formant_synthesizer.cpp
    src/tts/prosody_controller.cpp
    src/tts/pcm_generator.cpp
    src/tts/tts_engine.cpp
    src/language/language_engine.cpp
    src/language/language_pipeline.cpp
    src/memory/memory_engine.cpp
    src/ai_engine/llm_engine.cpp
    src/config/config_manager.cpp
    src/core/runtime_coordinator.cpp
    src/database/hbin_database_io.cpp
    src/database/database_manager.cpp
    src/vocabulary/vocabulary_managers.cpp
    src/morphology/morphology_manager.cpp
    src/grammar/grammar_manager.cpp
    src/semantic/semantic_manager.cpp
    src/intent/intent_manager.cpp
    src/dialogue/dialogue_manager.cpp
    src/context/context_knowledge_manager.cpp
    src/multilingual/multilingual_manager.cpp
    src/response/response_knowledge_manager.cpp
    src/tokenizer/unicode_processor.cpp
    src/tokenizer/tokenizer.cpp
    src/dataset_pipeline/dataset_importer.cpp
    src/dataset_pipeline/dataset_validator.cpp
    src/dataset_pipeline/dataset_pipeline.cpp
)

target_include_directories(friday_core_lib PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_options(friday_core_lib PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

if(ANDROID)
    add_library(friday_core SHARED
        src/platform/android/jni_bridge.cpp
    )
    target_link_libraries(friday_core PRIVATE
        friday_core_lib
        log
    )
else()
    enable_testing()
    add_executable(friday_rules_tests
        tests/friday_rules_tests.cpp
    )
    target_link_libraries(friday_rules_tests PRIVATE
        friday_core_lib
    )
    add_test(NAME FridayRulesTests COMMAND friday_rules_tests ${CMAKE_CURRENT_SOURCE_DIR}/../RULES)

    add_executable(conversational_db_tests
        tests/conversational_db_tests.cpp
    )
    target_link_libraries(conversational_db_tests PRIVATE
        friday_core_lib
    )
    add_test(NAME ConversationalDbTests COMMAND conversational_db_tests ${CMAKE_CURRENT_SOURCE_DIR}/../DATABASE)

    add_executable(vocab_db_tests
        tests/vocab_db_tests.cpp
    )
    target_link_libraries(vocab_db_tests PRIVATE
        friday_core_lib
    )
    add_test(NAME VocabDbTests COMMAND vocab_db_tests ${CMAKE_CURRENT_SOURCE_DIR}/../DATABASE)

    add_executable(morphology_db_tests
        tests/morphology_db_tests.cpp
    )
    target_link_libraries(morphology_db_tests PRIVATE
        friday_core_lib
    )
    add_test(NAME MorphologyDbTests COMMAND morphology_db_tests ${CMAKE_CURRENT_SOURCE_DIR}/../DATABASE)

    add_executable(grammar_db_tests
        tests/grammar_db_tests.cpp
    )
    target_link_libraries(grammar_db_tests PRIVATE
        friday_core_lib
    )
    add_test(NAME GrammarDbTests COMMAND grammar_db_tests ${CMAKE_CURRENT_SOURCE_DIR}/../DATABASE)

    add_executable(voice_engine_tests
        tests/voice_engine_tests.cpp
    )
    target_link_libraries(voice_engine_tests PRIVATE
        friday_core_lib
    )
    add_test(NAME VoiceEngineTests COMMAND voice_engine_tests ${CMAKE_CURRENT_SOURCE_DIR}/..)

    add_executable(dataset_pipeline_cli
        src/dataset_pipeline/dataset_pipeline_cli.cpp
    )
    target_link_libraries(dataset_pipeline_cli PRIVATE
        friday_core_lib
    )

    add_executable(friday_config_cli
        src/config/friday_config_cli.cpp
    )
    target_link_libraries(friday_config_cli PRIVATE
        friday_core_lib
    )

    add_executable(config_tests
        tests/config_tests.cpp
    )
    target_link_libraries(config_tests PRIVATE
        friday_core_lib
    )
    add_test(NAME ConfigTests COMMAND config_tests ${CMAKE_CURRENT_SOURCE_DIR}/..)
endif()

// Build identity only. Android lifecycle, rendering and OpenXR integration
// are separate work; this library is not an Android application.
extern "C" const char* bf2_quest_engine_source_commit() {
    return OBF2_COMMIT;
}

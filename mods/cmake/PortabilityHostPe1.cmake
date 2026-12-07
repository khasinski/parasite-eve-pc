# PE1 host forbidden list for CheckRePortability.cmake (docs/CROSS_GAME_HOSTING.md).
# Another native port supplies its own rules file via -DHOST_RULES=<path> (or a semicolon-separated
# list of files to check against multiple hosts at once) without editing CheckRePortability.cmake.
list(APPEND PORTABILITY_ENGINE_HEADERS
    "pe1/[^
>\"]+"
    "pe_game\\.h"
    "pe_hooks\\.h"
    "pe_imp_pe\\.h"
    "pe_mod_host\\.h"
    "pe_services\\.h"
)
list(APPEND PORTABILITY_TOKEN_REGEXES "^(g_|PE_HOOK_)")
list(APPEND PORTABILITY_HOST_TEXT_REGEXES "parasite eve|aya brea|(^|[^a-z])aya([^a-z]|$)")
list(APPEND PORTABILITY_HOST_IDS "pe1")

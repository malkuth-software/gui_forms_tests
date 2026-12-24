# Sixteen accent families: review aids

Astra's reference for env(palette-accent) (accent16 handoff, revision 1):
the authored table (`accent16.csv`), named fixtures (`fixtures.csv`) and a
dependency-free Node check (`verify.cjs`, run as `node verify.cjs` here).
They are review aids, not part of any build. `accent_family_tests` reads the
two CSV files as its independent reference and checks the product resolver
(src/core/theme_language/value/accent_families.hpp) against them.

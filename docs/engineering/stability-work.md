# Stabilizacja po audycie 2026-12-07

Zakres: wszystkie siedem punktów audytu, bez zmiany zachowania oryginalnej gry.
Bazowy commit: 539d6ae4e7c69aab3ecffa73cfa37ca4111fd983.

Żaden punkt nie jest ukończony bez opisanej poniżej weryfikacji.

| Obszar | Stan | Wymagany dowód domknięcia |
| --- | --- | --- |
| UTF-8 I/O i transakcje | w toku | Unicode/long-path/UNC, błędy zapisu/close/rename, przerwanie wieloplikowego commit i recovery; migracja wszystkich writerów |
| Ekwipunek i kombinacje modów | do zrobienia | wspólne operacje mutacji, regresje #366 i profile vanilla/stacks/catalog/shops/mods-off/load/EX/capacity |
| Tekst i lifecycle UI | w toku | wspólny helper, CJK/truncated/tiny/variable metrics pod ASan; reset/nesting i własność ekranów |
| Reset gry i format dysku | do zrobienia | kontrakty właścicieli, wspólny bounded reader, cold/new/load/death/reset/disc/EX USA/JP |
| CI i scenariusze | do zrobienia | ASan/UBSan, parser fuzz smoke, manifest wymaganych testów bez skip; retail replay i Android device evidence |
| Odpowiedzialności hosta | do zrobienia | doprecyzowane zasady architektury, moduły I/O i paczek, niezmienione publiczne zachowanie |
| Dojrzałość i wydania | do zrobienia | status/zależności/testy modułów, manifest SHA/PR/version/artifacts/checksums/signatures/smoke przed publish |

## Bieżące zmiany

- Wspólny helper label fitting w pe_gametext.h, używany przez ekran oraz viewer.
- Regresje granic glifów i niezamkniętych małych buforów w fixture Bestiary.
- Windowsowe I/O: ścisła konwersja UTF-8 do UTF-16, absolutne ścieżki extended/UNC, operacje W.
- Catalog commit zachowuje poprzedni plik, jeśli podmiana się nie powiedzie.

## Walidacja etapu pierwszego

- Natywny executable z domyślnymi modami: build Debug zakończony powodzeniem.
- Sześć wymaganych scenariuszy CTest: passed, zero skips; powtórzone z PE_SANITIZERS=ON (ASan+UBSan).
- Program Windows / MinGW uruchomiony pod Wine z ACP 1252: UTF-8 open/mkdir/remove/publish/replace i ścieżka >260 znaków passed. Sprawdzono konwersję UNC; zdalny udział UNC i fizyczny Windows pozostają do sprawdzenia.
- JSON libFuzzer: 10000 deterministycznych wejść pod LLVM ASan/UBSan, bez błędów. Apple Clang na tym Macu nie zawiera libFuzzer runtime: workflow używa pełnego Homebrew LLVM. Target CMake z pełnym LLVM również zbudowany, fuzz smoke CTest passed.
- Runner suite testowany przez rzeczywisty CTest: odrzuca missing/duplicate/skip/failure, akceptuje pass.

To nie domyka całych obszarów. Nadal wymagane są recovery wieloplikowe, lifecycle UI, scenariusze ekwipunku, reset gry, retail replay, urządzenie Android i pipeline wydania.

- Dodatkowo: host-settings passed pod ASan/UBSan; pełny native executable również zbudowany z sanitizatorami.

## Ustalenia do kolejnego etapu

- PR 367 (cdbecdbb80f51777f50d513f770be4a2b536063a): poprawia faktyczne ID Tool/Super Tool oraz brak hooka dodawania przedmiotu w Loot All. Przejrzany diff; integracja i rozszerzone inwarianty jeszcze niewykonane.
- PR 368 (ca176be14285d55ae42999483be52c0bf0c19a9e): resize pojemności katalogu. Do oceny wspólnie ze stacks i API przenoszenia slotów.
- PR 369/370/371 nadal otwarte; metadane odczytano, nie scalano.
- Lokalne refy refs/stability-review/367..371 zachowują wejścia przeglądu. Usunąć po zakończeniu integracji.
- Kontrola MinGW syntax-only: 42 zmienione pliki C modów przeszły. Znalezioną kolizję WinAPI LoadImage/PsyQ usunięto w wspólnym nagłówku. Nie jest to pełny build Windows.
- PE_SANITIZERS używa O1, aby zachować eliminację nieużywanych ścieżek oryginalnych modułów w izolowanych fixture. Brakująca granica init hosta w menu ABI fixture otrzymała jawny stub z assert.
- Ryzyko znalezione w PR 368: compaction przenosi bezpośrednio identyfikatory slotów oraz wybrane indeksy, bez jawnego przeniesienia ilości stosu / powiadomienia providerów. Przed integracją trzeba odtworzyć shrink z wielosztukowym stosem w ogonie, zarezerwowanymi slotami i wyposażeniem oraz przenieść resize do wspólnego API. Samo zielone catalog-rules nie dowodzi zgodności ze stacks.

## Rozszerzenie weryfikacji

Pełny build z ASan/UBSan i O1 zbudował wszystkie targety. Pierwsza pełna seria
333 testów wykazała 4 błędy (154 scenariusze bez zewnętrznych fixture pominięte):

- Production Combat Styles: tworzenie offsetu OT z null, gdy renderer niegotowy.
  Dodano guard Rally i Channeler oraz scenariusze braku tablicy.
- Production skin rows: koniec całej tablicy wyliczany od pierwszego wiersza;
  rozpoznawanie cudzych buforów używało porównań wskaźników niezależnych alokacji.
  Zmieniono na sprawdzany zakres uintptr_t, bez null arithmetic i przepełnienia.
- Fixture katalogu odczytywało 6/7 bajtów z krótszych badge strings; ograniczono
  porównania do rzeczywistej długości skopiowanego tekstu.
- Fixture assetów ustawiało hint audio o niższym priorytecie niż zmienna środowiskowa;
  jawne SDL_HINT_OVERRIDE zapewnia wymaganą przez test konfigurację dummy.

Pięć ukierunkowanych regresji po poprawkach passed pod ASan/UBSan. Cztery
scenariusze dołączono do wymaganej suite. Powtórzenie całej serii: 333 testy, zero błędów, 179 passed / 154 skipped (fixture zewnętrzne/platformowe).

## Stan zachowany

Draft PR: https://github.com/khasinski/parasite-eve-pc/pull/372
Gałąź: improve/code-audit-stability, worktree /Users/hasik/Projects/pe-code-stability.
CI wieloplatformowe uruchomione. Żaden z siedmiu obszarów nie został oznaczony
jako w pełni zakończony: ta seria domyka konkretne błędy i dostarcza bramkę testową.
Lokalne raporty: out/all-sanitized.junit.xml, out/suite-sanitizers.log,
out/windows-utf8.log, out/windows-syntax.json, out/fuzz-llvm.log.

## Trwały zapis kostiumów

- Writer używa prywatnego katalogu `.pe-skin.txn`, z kopiami OLD i staging NEW.
  READY oznacza rollback przy restarcie, atomowo publikowany COMMIT zachowuje NEW.
  Recovery nie zużywa backupów, więc ponowne przerwanie recovery jest bezpieczne.
- Podgląd oraz pełny i pokojowy loader odzyskują dane i trzymają wspólną blokadę
  przez cały odczyt. Stały plik `.pe-skin.lock` nie jest usuwany (stabilny inode).
- Fault injection obejmuje open, częściowe write, flush, close, replace i remove.
- Próby ASan/UBSan i Windows/Wine: 42 granice publikacji, 12 granic recovery,
  oraz blokada między procesami passed; rozszerzone 27 crashy write i 41 crashy
  cleanup również passed natywnie (rozszerzona seria Wine passed).
- To odporność na zakończenie procesu. Nie stanowi dowodu odporności na utratę
  zasilania ani awarię dysku; takie gwarancje wymagałyby osobnego testu filesystemu.

## Poprawki po zdalnym CI

- Edytor pakietów z -Wall -Wextra -Werror: helpery nagłówka jako static inline,
  jawny zgodny prototyp POSIX fileno dla strict C11. Lokalny test edytora passed;
  ten sam program kompiluje się także z MinGW -Werror.
- Windows catalog-commit: pełna rzeczywista closure importera poza store, który
  fixture już włącza. Nie polega na odrzuceniu nierozwiązanych funkcji przez GC.
- Weryfikacja PR 368: s_extra w stacks jest indeksowane listą i ID, nie slotem.
  Samo przesunięcie kotwicy stosu nie dowodzi utraty ilości. Pierwotne ryzyko w
  notatce pozostaje hipotezą do regresji, nie ustalonym błędem PR-a.

## Wymagane zestawy zamiast liczników CI

Linux i Windows korzystają z jawnych manifestów native-source (30), native-runtime
(29), mod-features (20); Windows dodatkowo host-integration (21, z fixture setup).
Nie ma już asercji samych liczb 30/20/21 dla tych grup. Lokalnie trzy pierwsze
passed z zero skips. Host-integration został poprawnie odrzucony na macOS, bo
android_save_export_snapshot_host jest testem tylko dla Windows; jego dowodem
będzie natywny job Windows, nie zaliczenie pozostałych 20 przypadków.

Uszkodzona maska dziennika kostiumu jest wykrywana przez CRC32; regresja sprawdza
odmowę recovery bez usunięcia modelu lub backupu, a potem poprawne recovery po
przywróceniu markera. Fixture modelu używa teraz rzeczywistych katalogów, zgodnie
z kontraktem blokowania całego zestawu, zamiast mapować nazwę katalogu na plik.

ADB sprawdzone: brak podłączonych urządzeń. Pytanie o fizyczny Android wysłano
asynchronicznie; pozostałe punkty są niezależne i nadal wykonywane.

Pełna seria po dzienniku i aktualizacji fixture modelu: 333 testy, zero błędów,
179 passed / 154 skipped pod ASan/UBSan. Wyeksportowane źródła PS5 sprawdzone.
Nowe zmiany gotowe do ponownego zdalnego CI; wynik starego SHA nie zastępuje nowego.

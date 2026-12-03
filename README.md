# Gitara FX

Efekty gitarowe pisane od zera, ze wspólnymi silnikami dźwięku w czystym C:

| Folder | Co to jest | Gdzie działa |
|---|---|---|
| `chorus-auv3/` | **Vintage Ensemble** – chorus i vibrato w stylu Boss CE-1, wtyczka Audio Unit (AUv3) | GarageBand na iPhone/iPad |
| `effects-android/` | **Gitara FX** – aplikacja do grania na żywo: Vintage Ensemble + **Lo-Fi Codec** (zepsuty cyfrowy dźwięk), nagrywanie WAV | Android 10+ (najlepiej z interfejsem USB) |

Silniki dźwięku: `chorus-auv3/DSP/ChorusDSP.c` (chorus/vibrato) i `effects-android/dsp/LofiDSP.c` (lo-fi).
Oba mają testy, które działają na zwykłym komputerze (szczegóły w README każdego folderu).

## Pobieranie

GitHub Actions buduje pliki przy każdej zmianie i wystawia je w wydaniach (Releases):

- iPhone/iPad: `BBDChorus.ipa` (wydanie `chorus-ios`) – instalacja przez Sideloadly, patrz `chorus-auv3/README.md`
- Android: `GitaraFX.apk` (wydanie `gitara-fx-android`) – patrz `effects-android/README.md`

Repozytorium jest prywatne, więc do pobrania plików z wydań trzeba być zalogowanym na GitHubie
(na telefonie: w przeglądarce albo w aplikacji GitHub).

Efekty to niezależne implementacje brzmienia w duchu klasycznych pedałów – nie kopiują kodu,
układów ani wyglądu oryginałów.

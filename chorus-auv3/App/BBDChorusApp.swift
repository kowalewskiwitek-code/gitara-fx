import SwiftUI

/// Aplikacja-kontener. Sama nie przetwarza dźwięku – „wiezie” wtyczkę Audio Unit,
/// którą GarageBand znajduje po instalacji (warto uruchomić tę aplikację raz).
@main
struct BBDChorusApp: App {
    var body: some Scene {
        WindowGroup { InstructionsView() }
    }
}

struct InstructionsView: View {
    var body: some View {
        NavigationView {
            List {
                Section {
                    Text("Wtyczka jest zainstalowana. Używasz jej w GarageBand (lub innej aplikacji obsługującej Audio Unit), ta aplikacja nie musi być otwarta.")
                }
                Section("Jak włączyć w GarageBand") {
                    Label("Otwórz projekt i wybierz ścieżkę gitary (Amp lub Audio Recorder).", systemImage: "1.circle")
                    Label("Stuknij ikonę ustawień ścieżki, potem „Wtyczki i EQ”.", systemImage: "2.circle")
                    Label("Stuknij „Edytuj”, potem „+” w pustym slocie.", systemImage: "3.circle")
                    Label("Wybierz „Audio Units” → „DIY FX” → „Vintage Ensemble”.", systemImage: "4.circle")
                    Label("Stuknij nazwę wtyczki, żeby otworzyć pokrętła.", systemImage: "5.circle")
                }
                Section("Pokrętła (jak w Boss CE-1)") {
                    Text("LEVEL – głośność wyjścia (80% = bez zmiany)")
                    Text("INPUT – Normal albo High (mocniejszy, cieplejszy preamp)")
                    Text("CHORUS / VIBRATO – tryb pracy (w oryginale footswitch)")
                    Text("INTENSITY – chorus: prędkość falowania ok. 0,4–3 Hz")
                    Text("VIB RATE i VIB DEPTH – vibrato: prędkość ok. 3–11 Hz i głębokość")
                    Text("OUTPUT – Mono (czysty + efekt) albo Stereo (lewy czysty, prawy efekt)")
                }
                Section("Na start") {
                    Text("Klasyczny chorus: INTENSITY ok. 40%, LEVEL 80%, wyjście Mono. Gotowe presety są w menu „Presety” na wtyczce.")
                }
            }
            .navigationTitle("Vintage Ensemble")
        }
        .navigationViewStyle(.stack)
    }
}

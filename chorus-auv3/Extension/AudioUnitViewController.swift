import AudioToolbox
import CoreAudioKit
import SwiftUI

/// Punkt wejścia rozszerzenia: GarageBand tworzy przez tę klasę Audio Unit i jego widok.
public final class AudioUnitViewController: AUViewController, AUAudioUnitFactory {

    private var audioUnit: BBDChorusAudioUnit?
    private var hosting: UIHostingController<PedalView>?
    private let model = PedalModel()

    public override func viewDidLoad() {
        super.viewDidLoad()
        preferredContentSize = CGSize(width: 440, height: 420)

        let host = UIHostingController(rootView: PedalView(model: model))
        host.view.backgroundColor = .clear
        addChild(host)
        host.view.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(host.view)
        NSLayoutConstraint.activate([
            host.view.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            host.view.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            host.view.topAnchor.constraint(equalTo: view.topAnchor),
            host.view.bottomAnchor.constraint(equalTo: view.bottomAnchor),
        ])
        host.didMove(toParent: self)
        hosting = host
    }

    public func createAudioUnit(with componentDescription: AudioComponentDescription) throws -> AUAudioUnit {
        let unit = try BBDChorusAudioUnit(componentDescription: componentDescription, options: [])
        audioUnit = unit
        DispatchQueue.main.async { [model] in model.connect(to: unit) }
        return unit
    }
}

/// Łączy pokrętła z parametrami Audio Unit (w obie strony – także automatyka i presety hosta).
final class PedalModel: ObservableObject {
    typealias Param = BBDChorusAudioUnit.Param

    @Published private(set) var values: [Param: Double] = Dictionary(
        uniqueKeysWithValues: Param.allCases.map { p in
            (p, Double(chorus_default_param(p.dspIndex)) * (p.isSwitch ? 1 : 100))
        })
    @Published var presetName = ""

    private weak var tree: AUParameterTree?
    private var token: AUParameterObserverToken?
    private weak var unit: AUAudioUnit?
    private var presetObservation: NSKeyValueObservation?

    func connect(to unit: AUAudioUnit) {
        guard let tree = unit.parameterTree else { return }
        self.unit = unit
        self.tree = tree
        refreshAll()
        token = tree.token(byAddingParameterObserver: { [weak self] _, _ in
            DispatchQueue.main.async { self?.refreshAll() }
        })
        presetObservation = unit.observe(\.currentPreset, options: [.initial, .new]) { [weak self] unit, _ in
            DispatchQueue.main.async { self?.presetName = unit.currentPreset?.name ?? "" }
        }
    }

    deinit {
        if let token = token { tree?.removeParameterObserver(token) }
    }

    private func refreshAll() {
        guard let tree = tree else { return }
        var next = values
        for p in Param.allCases {
            if let v = tree.parameter(withAddress: p.rawValue)?.value { next[p] = Double(v) }
        }
        values = next
    }

    func value(_ p: Param) -> Double { values[p] ?? 0 }
    func isOn(_ p: Param) -> Bool { value(p) >= 0.5 }

    func set(_ p: Param, _ v: Double) {
        values[p] = v
        tree?.parameter(withAddress: p.rawValue)?.setValue(AUValue(v), originator: token)
    }

    func binding(_ p: Param) -> Binding<Double> {
        Binding(get: { self.value(p) }, set: { self.set(p, $0) })
    }

    func toggleBinding(_ p: Param) -> Binding<Bool> {
        Binding(get: { self.isOn(p) }, set: { self.set(p, $0 ? 1 : 0) })
    }

    var presets: [AUAudioUnitPreset] { unit?.factoryPresets ?? [] }

    func apply(_ preset: AUAudioUnitPreset) {
        unit?.currentPreset = preset
        refreshAll()
    }
}

struct PedalView: View {
    @ObservedObject var model: PedalModel

    private var vibrato: Bool { model.isOn(.mode) }

    var body: some View {
        ScrollView {
            VStack(spacing: 14) {
                header

                // Sekcja preampu.
                HStack(alignment: .center, spacing: 16) {
                    Knob(title: "LEVEL", value: model.binding(.level), defaultValue: 80)
                    VStack(alignment: .leading, spacing: 6) {
                        Text("INPUT").font(.caption.weight(.bold)).opacity(0.8)
                        Picker("Input", selection: model.toggleBinding(.input)) {
                            Text("Normal").tag(false)
                            Text("High").tag(true)
                        }
                        .pickerStyle(.segmented)
                        Text("OUTPUT").font(.caption.weight(.bold)).opacity(0.8)
                        Picker("Output", selection: model.toggleBinding(.output)) {
                            Text("Mono").tag(false)
                            Text("Stereo").tag(true)
                        }
                        .pickerStyle(.segmented)
                    }
                    .frame(maxWidth: 220)
                }

                // Przełącznik trybu – w oryginale footswitch.
                Picker("Mode", selection: model.toggleBinding(.mode)) {
                    Text("CHORUS").tag(false)
                    Text("VIBRATO").tag(true)
                }
                .pickerStyle(.segmented)

                HStack(alignment: .top, spacing: 18) {
                    Knob(title: "INTENSITY", value: model.binding(.intensity), defaultValue: 40)
                        .opacity(vibrato ? 0.35 : 1)
                    Rectangle().fill(Color.white.opacity(0.25)).frame(width: 1, height: 110)
                    Knob(title: "VIB RATE", value: model.binding(.vibRate), defaultValue: 40)
                        .opacity(vibrato ? 1 : 0.35)
                    Knob(title: "VIB DEPTH", value: model.binding(.vibDepth), defaultValue: 50)
                        .opacity(vibrato ? 1 : 0.35)
                }

                Text(model.isOn(.output)
                     ? "Stereo: lewy kanał czysty, prawy z efektem (na ścieżce stereo)."
                     : "Mono: sygnał czysty i efekt zmiksowane.")
                    .font(.caption2).opacity(0.75)
                    .multilineTextAlignment(.center)
            }
            .padding(18)
        }
        .foregroundColor(.white)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(
            RoundedRectangle(cornerRadius: 18)
                .fill(LinearGradient(colors: [Color(red: 0.20, green: 0.22, blue: 0.25),
                                              Color(red: 0.09, green: 0.10, blue: 0.12)],
                                     startPoint: .top, endPoint: .bottom))
        )
        .padding(8)
    }

    private var header: some View {
        HStack {
            VStack(alignment: .leading, spacing: 2) {
                Text("VINTAGE ENSEMBLE").font(.system(size: 19, weight: .heavy, design: .rounded))
                Text("chorus i vibrato w stylu CE-1").font(.caption).opacity(0.75)
            }
            Spacer()
            Menu {
                ForEach(model.presets, id: \.number) { preset in
                    Button(preset.name) { model.apply(preset) }
                }
            } label: {
                Label(model.presetName.isEmpty ? "Presety" : model.presetName, systemImage: "slider.horizontal.3")
                    .font(.footnote.weight(.semibold))
                    .lineLimit(1)
                    .padding(.horizontal, 10).padding(.vertical, 6)
                    .background(Capsule().fill(Color.white.opacity(0.18)))
            }
        }
    }
}

/// Pokrętło 0…100: przeciągnij w górę/dół, dwuklik = wartość domyślna.
struct Knob: View {
    let title: String
    @Binding var value: Double
    var defaultValue: Double = 50
    @State private var dragStart: Double?

    private var angle: Angle { .degrees(-135 + 270 * value / 100) }

    var body: some View {
        VStack(spacing: 6) {
            ZStack {
                Circle()
                    .trim(from: 0, to: 0.75)
                    .stroke(Color.white.opacity(0.25), style: StrokeStyle(lineWidth: 4, lineCap: .round))
                    .rotationEffect(.degrees(135))
                Circle()
                    .trim(from: 0, to: 0.75 * value / 100)
                    .stroke(Color(red: 0.55, green: 0.80, blue: 1.0), style: StrokeStyle(lineWidth: 4, lineCap: .round))
                    .rotationEffect(.degrees(135))
                Circle()
                    .fill(RadialGradient(colors: [Color(white: 0.40), Color(white: 0.10)],
                                         center: .topLeading, startRadius: 2, endRadius: 60))
                    .padding(9)
                    .shadow(radius: 3, y: 2)
                Capsule()
                    .fill(Color.white)
                    .frame(width: 4, height: 16)
                    .offset(y: -20)
                    .rotationEffect(angle)
            }
            .frame(width: 76, height: 76)
            .contentShape(Rectangle())
            .gesture(
                DragGesture(minimumDistance: 0)
                    .onChanged { g in
                        if dragStart == nil { dragStart = value }
                        let v = (dragStart ?? value) - Double(g.translation.height) * 0.6
                        value = min(100, max(0, v.rounded()))
                    }
                    .onEnded { _ in dragStart = nil }
            )
            .onTapGesture(count: 2) { value = defaultValue }
            .accessibilityElement()
            .accessibilityLabel(title)
            .accessibilityValue("\(Int(value)) procent")
            .accessibilityAdjustableAction { dir in
                value = min(100, max(0, value + (dir == .increment ? 5 : -5)))
            }

            Text(title).font(.caption.weight(.bold)).lineLimit(1).minimumScaleFactor(0.7)
            Text("\(Int(value))%").font(.caption2.monospacedDigit()).opacity(0.8)
        }
        .frame(minWidth: 76)
    }
}

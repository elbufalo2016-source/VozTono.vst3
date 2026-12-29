#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <atomic>
#include <vector>
using namespace juce;

static const char* NOTES[] = {"Do","Do#","Re","Re#","Mi","Fa","Fa#","Sol","Sol#","La","La#","Si"};
static const char* ROOTS[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};

struct Event { int note; float secs; };   // note = -1 es silencio
struct Chord { int root; std::vector<int> iv; String suffix;
  String name() const { return String(ROOTS[root]) + suffix; } };

class VozProcessor : public AudioProcessor {
public:
  static constexpr int N = 4096, MAX = 4096;
  VozProcessor() : AudioProcessor(BusesProperties().withInput("In", AudioChannelSet::stereo(), true)
                                                   .withOutput("Out", AudioChannelSet::stereo(), true)) {}
  std::atomic<bool> listening{true};
  std::atomic<float> hz{0.0f};
  std::array<std::atomic<int>, MAX> notes{};
  std::array<std::atomic<float>, MAX> lengths{};
  std::atomic<int> count{0};

  void prepareToPlay(double sr, int) override { rate = sr; fill = 0; candidate = current = -1; }
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& l) const override {
    return l.getMainInputChannelSet() == l.getMainOutputChannelSet() && !l.getMainInputChannelSet().isDisabled(); }

  // El audio pasa sin cambios; solo se analiza el primer canal
  void processBlock(AudioBuffer<float>& b, MidiBuffer&) override {
    if (!listening) { hz = 0; fill = 0; return; }
    const float* in = b.getReadPointer(0);
    for (int i = 0; i < b.getNumSamples(); ++i) {
      window[(size_t) fill++] = in[i];
      if (fill == N) { analyse(); fill = 0; }
    }
  }

  std::vector<Event> events() const {
    std::vector<Event> v;
    for (int i = 0, n = count.load(); i < n; ++i) v.push_back({notes[(size_t) i].load(), lengths[(size_t) i].load()});
    return v;
  }
  void reset() { count = 0; }

  AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }
  const String getName() const override { return "VozTono"; }
  bool acceptsMidi() const override { return false; }
  bool producesMidi() const override { return false; }
  double getTailLengthSeconds() const override { return 0; }
  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const String getProgramName(int) override { return {}; }
  void changeProgramName(int, const String&) override {}
  void getStateInformation(MemoryBlock&) override {}
  void setStateInformation(const void*, int) override {}

private:
  double rate = 44100;
  std::array<float, N> window{};
  std::array<float, N / 2> d{};
  int fill = 0, candidate = -1, current = -1;

  // Detector de tono (algoritmo YIN)
  float detect() {
    float energy = 0;
    for (float s : window) energy += s * s;
    if (std::sqrt(energy / N) < 0.01f) return 0;
    const int lo = jmax(2, (int) (rate / 1000.0)), hi = jmin(N / 2 - 1, (int) (rate / 70.0));
    float sum = 0;
    for (int t = 1; t <= hi; ++t) {
      float x = 0;
      for (int i = 0; i < N / 2; ++i) { float k = window[(size_t) i] - window[(size_t) (i + t)]; x += k * k; }
      sum += x;
      d[(size_t) t] = sum > 0 ? x * (float) t / sum : 1.0f;
    }
    for (int t = lo; t < hi; ++t)
      if (d[(size_t) t] < 0.15f) {
        while (t + 1 < hi && d[(size_t) t + 1] < d[(size_t) t]) ++t;
        const float a = d[(size_t) t - 1], m = d[(size_t) t], c = d[(size_t) t + 1], den = a - 2 * m + c;
        return (float) (rate / (t + (den != 0 ? 0.5f * (a - c) / den : 0.0f)));
      }
    return 0;
  }

  void analyse() {
    const float f = detect();
    hz = f;
    const int n = f > 0 ? roundToInt(69 + 12 * std::log2(f / 440.0f)) : -1;
    if (n == candidate) current = n;          // dos bloques iguales = nota estable
    candidate = n;
    const float secs = (float) (N / rate);
    const int c = count.load();
    if (c > 0 && notes[(size_t) c - 1].load() == current) lengths[(size_t) c - 1] = lengths[(size_t) c - 1] + secs;
    else if (c < MAX && (c > 0 || current >= 0)) { notes[(size_t) c] = current; lengths[(size_t) c] = secs; count = c + 1; }
  }
};

struct Key { int root = 0; bool minor = false; float confidence = 0; };

static Key findKey(const std::vector<Event>& ev, int forced) {   // forced: -1 auto, 0 mayor, 1 menor
  static const float P[2][12] = {{6.35f,2.23f,3.48f,2.33f,4.38f,4.09f,2.52f,5.19f,2.39f,3.66f,2.29f,2.88f},
                                 {6.33f,2.68f,3.52f,5.38f,2.60f,3.53f,2.54f,4.75f,3.98f,2.69f,3.34f,3.17f}};
  float h[12] = {}, mean = 0;
  for (auto& e : ev) if (e.note >= 0) h[e.note % 12] += e.secs;
  for (float x : h) mean += x / 12;
  Key best; float score = -2;
  for (int m = 0; m < 2; ++m) {
    if (forced >= 0 && m != forced) continue;
    float pm = 0; for (float x : P[m]) pm += x / 12;
    for (int r = 0; r < 12; ++r) {
      float a = 0, b = 0, c = 0;
      for (int i = 0; i < 12; ++i) { float x = h[(r + i) % 12] - mean, y = P[m][i] - pm; a += x * y; b += x * x; c += y * y; }
      const float s = b > 0 ? a / std::sqrt(b * c) : 0;
      if (s > score) { score = s; best = {r, m == 1, jmax(0.0f, s)}; }
    }
  }
  return best;
}

static Chord degree(const Key& k, int deg, bool seventh) {
  static const int MAJ[] = {0,2,4,5,7,9,11}, MIN[] = {0,2,3,5,7,8,10};
  const int* s = k.minor ? MIN : MAJ;
  auto pitch = [&](int i) { return s[i % 7] + 12 * (i / 7); };
  const int base = pitch(deg), third = pitch(deg + 2) - base, fifth = pitch(deg + 4) - base, sev = pitch(deg + 6) - base;
  Chord c{(k.root + base) % 12, {0, third, fifth}, fifth == 6 ? "dim" : third == 3 ? "m" : ""};
  if (seventh) { c.iv.push_back(sev);
    c.suffix = fifth == 6 ? "m7b5" : sev == 11 ? "maj7" : third == 3 ? "m7" : "7"; }
  return c;
}

// Un acorde cada 2 segundos, el que mejor encaje con las notas cantadas
static std::vector<Chord> harmonise(const std::vector<Event>& ev, const Key& k) {
  std::vector<Chord> out;
  float h[12] = {}, t = 0, voiced = 0;
  auto close = [&] {
    if (voiced > 0) {
      Chord best; float score = -1.0e9f;
      for (int d = 0; d < 7; ++d) for (bool sev : {false, true}) {
        Chord c = degree(k, d, sev);
        float s = sev ? -0.05f * voiced : 0.0f;
        for (int iv : c.iv) s += h[(c.root + iv) % 12];
        if (d == 0 || d == 3 || d == 4) s += 0.02f * voiced;
        if (s > score) { score = s; best = c; }
      }
      out.push_back(best);
    }
    std::fill(h, h + 12, 0.0f); t = voiced = 0;
  };
  for (auto& e : ev) {
    float left = e.secs;
    while (left > 0.0001f) {
      const float use = jmin(left, 2.0f - t);
      if (e.note >= 0) { h[e.note % 12] += use; voiced += use; }
      t += use; left -= use;
      if (t >= 1.999f) close();
    }
  }
  close();
  return out;
}

class VozEditor : public AudioProcessorEditor, public DragAndDropContainer, private Timer {
  const Colour bg{0xff1B1530}, panel{0xff261E42}, line{0xff3D3263}, text{0xffF4F0FF}, muted{0xffB7ADD6}, amber{0xffFFB547}, coral{0xffFF7A8A};
  struct DragButton : TextButton {
    std::function<void()> drag;
    void mouseDrag(const MouseEvent& e) override { if (e.getDistanceFromDragStart() > 8 && drag) drag(); }
  };
  VozProcessor& p;
  TextButton listen, clear{"Borrar"}, major{"Mayor"}, minor{"Menor"};
  std::array<TextButton, 3> prog;
  DragButton midi;
  std::vector<Event> ev;
  std::vector<Chord> chords;
  Key key;
  int forced = -1, chosen = 0;
  bool dragging = false;

public:
  explicit VozEditor(VozProcessor& pr) : AudioProcessorEditor(pr), p(pr) {
    for (auto* b : std::initializer_list<Button*>{&listen, &clear, &major, &minor, &prog[0], &prog[1], &prog[2], &midi}) {
      addAndMakeVisible(b);
      b->setColour(TextButton::buttonColourId, panel);
      b->setColour(TextButton::buttonOnColourId, amber);
      b->setColour(TextButton::textColourOffId, text);
      b->setColour(TextButton::textColourOnId, bg);
    }
    listen.onClick = [this] { p.listening = !p.listening.load(); };
    clear.onClick = [this] { p.reset(); };
    major.onClick = [this] { forced = forced == 0 ? -1 : 0; };
    minor.onClick = [this] { forced = forced == 1 ? -1 : 1; };
    for (int i = 0; i < 3; ++i) prog[(size_t) i].onClick = [this, i] { chosen = i; };
    midi.setButtonText("Arrastrar MIDI a tu DAW");
    midi.drag = [this] { exportMidi(); };
    setSize(1200, 760);
    setResizable(true, true);
    setResizeLimits(900, 570, 1800, 1140);
    timerCallback();
    startTimerHz(15);
  }

  std::vector<Chord> progression(int i) const {
    static const int MAJ[3][4] = {{0,4,5,3},{0,5,3,4},{1,4,0,0}}, MIN[3][4] = {{0,5,2,6},{0,3,6,2},{0,6,5,4}};
    std::vector<Chord> v;
    for (int d : (key.minor ? MIN : MAJ)[i]) v.push_back(degree(key, d, false));
    return v;
  }

  // Pista 1: melodia. Pista 2: acordes (uno cada 2 s; sin voz, la progresion elegida)
  void exportMidi() {
    if (dragging) return;
    MidiFile file; file.setTicksPerQuarterNote(960);
    MidiMessageSequence mel, harm;
    mel.addEvent(MidiMessage::tempoMetaEvent(500000));
    double t = 0;
    auto add = [](MidiMessageSequence& s, int ch, int n, double a, double b) {
      s.addEvent(MidiMessage::noteOn(ch, n, (uint8) 90), a * 1920);
      s.addEvent(MidiMessage::noteOff(ch, n), b * 1920); };
    for (auto& e : ev) { if (e.note >= 0) add(mel, 1, e.note, t, t + e.secs); t += e.secs; }
    const auto list = chords.empty() ? progression(chosen) : chords;
    for (size_t i = 0; i < list.size(); ++i)
      for (int iv : list[i].iv) add(harm, 2, 48 + list[i].root + iv, 2.0 * (double) i, 2.0 * (double) (i + 1));
    file.addTrack(mel); file.addTrack(harm);
    auto f = File::getSpecialLocation(File::tempDirectory).getChildFile("VozTono.mid");
    f.deleteFile();
    { FileOutputStream out(f); if (!out.openedOk() || !file.writeTo(out)) return; }
    dragging = true;
    SafePointer<VozEditor> safe(this);
    if (!performExternalDragDropOfFiles({f.getFullPathName()}, false, &midi, [safe] { if (safe != nullptr) safe->dragging = false; }))
      dragging = false;
  }

  void resized() override {
    const float s = (float) getWidth() / 1200.0f;
    auto place = [s](Component& c, int x, int y, int w, int h) {
      c.setTransform(AffineTransform::scale(s)); c.setBounds(x, y, w, h); };
    place(clear, 880, 18, 120, 40); place(listen, 1014, 18, 166, 40);
    place(major, 58, 500, 88, 34); place(minor, 154, 500, 88, 34);
    for (int i = 0; i < 3; ++i) place(prog[(size_t) i], 38 + i * 236, 640, 222, 56);
    place(midi, 910, 640, 252, 56);
  }

  void paint(Graphics& g) override {
    g.fillAll(bg);
    g.addTransform(AffineTransform::scale((float) getWidth() / 1200.0f));
    auto say = [&g](const String& s, int x, int y, int w, int h, float size, Colour c, Justification j = Justification::centredLeft) {
      g.setColour(c); g.setFont(FontOptions(size)); g.drawText(s, x, y, w, h, j); };
    auto box = [&](int x, int y, int w, int h) { g.setColour(panel); g.fillRoundedRectangle((float) x, (float) y, (float) w, (float) h, 14); };
    say("VozTono", 20, 20, 130, 36, 28, amber);
    say(String::fromUTF8("Tu voz, convertida en acordes"), 155, 24, 300, 30, 14, muted);
    box(20, 76, 260, 476); box(294, 76, 622, 476); box(930, 76, 250, 476); box(20, 592, 1160, 124);
    const auto mid = Justification::centred;
    say("Tonalidad", 20, 88, 260, 24, 16, text, mid);
    Path ring; ring.addCentredArc(150, 217, 88, 88, 0, 0, MathConstants<float>::twoPi * key.confidence, true);
    g.setColour(line); g.drawEllipse(62, 129, 176, 176, 12);
    g.setColour(amber); g.strokePath(ring, PathStrokeType(12));
    const bool has = key.confidence > 0;
    say(has ? NOTES[key.root] : "--", 70, 170, 160, 64, 56, text, mid);
    say(has ? (key.minor ? "menor" : "mayor") : "canta algo", 70, 234, 160, 30, 18, text, mid);
    say("Ajuste " + String(roundToInt(key.confidence * 100)) + " %", 20, 320, 260, 20, 13, muted, mid);
    const float f = p.hz;
    const float m = f > 0 ? 69 + 12 * std::log2(f / 440.0f) : 0;
    say("Nota que cantas", 20, 360, 260, 20, 13, muted, mid);
    say(f > 0 ? String(NOTES[roundToInt(m) % 12]) + String(roundToInt(m) / 12 - 1) : "--", 20, 384, 260, 44, 36, coral, mid);
    say(f > 0 ? String(roundToInt(f)) + " Hz, " + String(roundToInt((m - std::round(m)) * 100)) + " cents" : "", 20, 432, 260, 20, 13, muted, mid);

    say("Tu melodia en vivo", 312, 88, 300, 24, 16, text);
    const float right = 896, pps = 60;   // 60 px por segundo, rango Do2-Do6
    for (int n = 36; n <= 84; n += 12) {
      const float y = 520 - (float) (n - 36) * 8;
      g.setColour(line); g.drawHorizontalLine((int) y, 340, right);
      say("Do" + String(n / 12 - 1), 306, (int) y - 8, 34, 16, 11, muted);
    }
    float x = right;
    for (auto it = ev.rbegin(); it != ev.rend() && x > 340; ++it) {
      const float w = it->secs * pps; x -= w;
      if (it->note >= 36 && it->note <= 84) {
        g.setColour(it == ev.rbegin() ? coral : amber);
        g.fillRoundedRectangle(jmax(340.0f, x), 516 - (float) (it->note - 36) * 8, jmin(w, x + w - 340), 8, 4);
      }
    }

    say("Acordes detectados", 948, 88, 220, 24, 16, text);
    const int first = jmax(0, (int) chords.size() - 7);
    for (int i = first; i < (int) chords.size(); ++i) {
      const int y = 122 + (i - first) * 60;
      g.setColour(i == (int) chords.size() - 1 ? amber : line); g.drawRoundedRectangle(948, (float) y, 214, 50, 10, 1.5f);
      say(chords[(size_t) i].name(), 962, y, 190, 50, 22, text);
    }
    say("Progresiones compatibles con tu voz", 38, 604, 500, 24, 16, text);
    say("VST3 para Windows y macOS", 20, 724, 400, 24, 12, muted);
    say("FL Studio, Ableton Live, Cubase, Studio One", 680, 724, 500, 24, 12, muted, Justification::centredRight);
  }

private:
  void timerCallback() override {
    ev = p.events();
    key = findKey(ev, forced);
    chords = harmonise(ev, key);
    listen.setButtonText(p.listening ? "Escuchando" : "En pausa");
    listen.setToggleState(p.listening, dontSendNotification);
    major.setToggleState(key.confidence > 0 && !key.minor, dontSendNotification);
    minor.setToggleState(key.minor, dontSendNotification);
    for (int i = 0; i < 3; ++i) {
      String s; for (auto& c : progression(i)) s << c.name() << "  ";
      prog[(size_t) i].setButtonText(s.trim());
      prog[(size_t) i].setToggleState(i == chosen, dontSendNotification);
    }
    repaint();
  }
};

AudioProcessorEditor* VozProcessor::createEditor() { return new VozEditor(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VozProcessor(); }

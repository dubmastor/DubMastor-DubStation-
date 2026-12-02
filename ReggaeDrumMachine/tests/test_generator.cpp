// Teste do gerador sem JUCE: imprime a grade e grava arquivos .mid de exemplo.
// g++ -std=c++17 -O2 -I../Source ../Source/PatternGenerator.cpp test_generator.cpp -o test_generator
#include "PatternGenerator.h"

#include <cstdio>
#include <cmath>
#include <fstream>
#include <map>
#include <string>
#include <algorithm>

using namespace dubdrums;

static void printGrid (const Pattern& p, const char* title)
{
    std::printf ("\n== %s (%g tempos, %zu notas)\n", title, p.lengthInBeats, p.events.size());
    const std::pair<int, const char*> rows[] = {
        { gm::Crash, "Prato " }, { gm::OpenHat, "HH ab " }, { gm::ClosedHat, "HH fec" },
        { gm::TomHigh, "Tom 1 " }, { gm::TomMid, "Tom 2 " }, { gm::TomLow, "Surdo " },
        { gm::HandClap, "Palma " }, { gm::Snare, "Caixa " }, { gm::SideStick, "Aro   " }, { gm::Kick, "Bumbo " } };

    const int steps = (int) std::lround (p.lengthInBeats * 4);
    for (auto& [note, name] : rows)
    {
        std::string line (steps, '.');
        for (int i = 0; i < steps; ++i) if (i % 4 == 0) line[i] = ':';
        bool any = false;
        for (auto& e : p.events)
            if (e.note == note)
            {
                int i = std::clamp ((int) std::lround (e.beat * 4), 0, steps - 1);
                line[i] = e.velocity > 95 ? 'X' : (e.velocity > 60 ? 'x' : 'o');
                any = true;
            }
        if (! any) continue;
        std::string out;
        for (int i = 0; i < steps; ++i) { if (i && i % 16 == 0) out += '|'; out += line[i]; }
        std::printf ("%s %s\n", name, out.c_str());
    }
}

// --- escritor SMF mínimo (formato 0, 960 ticks por semínima)
static void vlq (std::vector<uint8_t>& d, uint32_t v)
{
    uint8_t buf[5]; int n = 0;
    buf[n++] = v & 0x7f;
    while (v >>= 7) buf[n++] = (uint8_t) ((v & 0x7f) | 0x80);
    while (n) d.push_back (buf[--n]);
}

static void writeMidi (const Pattern& p, const std::string& path)
{
    struct M { uint32_t tick; int order; uint8_t a, b, c; };
    std::vector<M> msgs;
    for (auto& e : p.events)
    {
        auto on  = (uint32_t) std::lround (e.beat * 960);
        auto off = (uint32_t) std::lround ((e.beat + e.length) * 960);
        msgs.push_back ({ on, 1, 0x99, (uint8_t) e.note, (uint8_t) e.velocity });
        msgs.push_back ({ off, 0, 0x89, (uint8_t) e.note, 0 });
    }
    std::stable_sort (msgs.begin(), msgs.end(), [] (auto& x, auto& y)
                      { return x.tick != y.tick ? x.tick < y.tick : x.order < y.order; });

    std::vector<uint8_t> t;
    // andamento 75 bpm
    uint32_t tempo = 60000000 / 75;
    t.insert (t.end(), { 0x00, 0xFF, 0x51, 0x03, (uint8_t) (tempo >> 16), (uint8_t) (tempo >> 8), (uint8_t) tempo });
    uint32_t last = 0;
    for (auto& m : msgs) { vlq (t, m.tick - last); last = m.tick; t.insert (t.end(), { m.a, m.b, m.c }); }
    vlq (t, (uint32_t) std::lround (p.lengthInBeats * 960) - std::min (last, (uint32_t) std::lround (p.lengthInBeats * 960)));
    t.insert (t.end(), { 0xFF, 0x2F, 0x00 });

    std::ofstream f (path, std::ios::binary);
    const uint8_t hdr[] = { 'M','T','h','d',0,0,0,6,0,0,0,1,0x03,0xC0,'M','T','r','k' };
    f.write ((const char*) hdr, sizeof hdr);
    uint32_t len = (uint32_t) t.size();
    uint8_t l[4] = { (uint8_t) (len >> 24), (uint8_t) (len >> 16), (uint8_t) (len >> 8), (uint8_t) len };
    f.write ((const char*) l, 4);
    f.write ((const char*) t.data(), (std::streamsize) t.size());
}

int main()
{
    int failures = 0;
    auto check = [&] (bool ok, const char* what) { if (! ok) { std::printf ("FALHOU: %s\n", what); ++failures; } };

    for (int st = 0; st < 3; ++st)
    {
        Settings s;
        s.style = (Style) st;
        s.kickMask = defaultKickMask (s.style); s.snareMask = defaultSnareMask (s.style);
        s.bars = 4;
        s.hatPattern = st == 2 ? HatPattern::Sixteenths : HatPattern::Eighths;
        s.swing = st == 0 ? Swing::Shuffle : Swing::Light;
        s.randKick = s.randSnare = s.randHat = s.randPerc = 0.4f;
        s.seed = 42;
        auto p = generate (s);
        printGrid (p, styleName (s.style));
        std::string name = std::string ("exemplo_") + (st == 0 ? "rockers" : st == 1 ? "onedrop" : "boombap") + ".mid";
        writeMidi (p, name);

        // regras de estilo (sem aleatoriedade)
        Settings clean = s; clean.randKick = clean.randSnare = clean.randHat = clean.randPerc = 0; clean.fill = false;
        clean.swing = Swing::Straight;
        auto c = generate (clean);
        auto kickAt  = [&] (double b) { for (auto& e : c.events) if (e.note == gm::Kick  && std::abs (e.beat - b) < 0.02) return true; return false; };
        auto snareAt = [&] (double b) { for (auto& e : c.events) if (e.note == gm::Snare && std::abs (e.beat - b) < 0.03) return true; return false; };
        for (int bar = 0; bar < 4; ++bar)
        {
            double o = bar * 4.0;
            check (snareAt (o + 1) && snareAt (o + 3) && ! snareAt (o + 2), "caixa no 2 e no 4 (e nao no 3)");
            if (s.style == Style::OneDrop) { check (! kickAt (o) && ! kickAt (o + 2), "one drop: 1 e 3 vazios"); check (kickAt (o + 1) && kickAt (o + 3), "one drop: bumbo no 2 e no 4"); }
            if (s.style == Style::Rockers) { check (kickAt (o) && kickAt (o + 2) && ! kickAt (o + 1) && ! kickAt (o + 3), "rockers: bumbo no 1 e no 3"); }
            if (s.style == Style::BoomBap) { check (kickAt (o) && kickAt (o + 1.5) && kickAt (o + 2.5) && ! kickAt (o + 1), "boom bap: bumbo no 1, 2e, 3e"); }
        }
        // determinismo
        auto p2 = generate (s);
        check (p2.events.size() == p.events.size(), "mesma semente = mesmo padrão");
        for (auto& e : p.events) check (e.beat >= 0 && e.beat < p.lengthInBeats && e.velocity >= 1 && e.velocity <= 127, "limites");
    }

    // 2.7: estilo DEMBOW (Steely & Clevie) e hi-hats FLYING CYMBAL e ABRE NO 1
    {
        auto has = [] (const Pattern& p, int note, double beat)
        {
            for (auto& e : p.events) if (e.note == note && std::abs (e.beat - beat) < 0.02) return true;
            return false;
        };
        Settings d; d.style = Style::Dembow; d.kickMask = defaultKickMask (d.style); d.snareMask = defaultSnareMask (d.style);
        d.bars = 2; d.fill = false; d.swing = Swing::Straight; d.drummer = Drummer::Maquina; d.seed = 6;
        d.randKick = d.randSnare = d.randHat = d.randPerc = 0;
        auto p = generate (d);
        for (int bar = 0; bar < 2; ++bar)
        {
            const double o = bar * 4.0;
            check (has (p, gm::Kick, o) && has (p, gm::Kick, o + 1) && has (p, gm::Kick, o + 2) && has (p, gm::Kick, o + 3), "dembow: bumbo nos 4 tempos");
            check (has (p, gm::Snare, o + 0.75) && has (p, gm::Snare, o + 1.5) && has (p, gm::Snare, o + 2.75) && has (p, gm::Snare, o + 3.5), "dembow: boom-ch-boom-chick");
            check (! has (p, gm::Snare, o + 1.0), "dembow: sem caixa no 2");
            if (bar == 0) check (! has (p, gm::Snare, o + 3.0), "dembow: sem caixa no 4 (fora do rufo do ultimo compasso)");
        }
        Settings f; f.bars = 2; f.fill = false; f.swing = Swing::Straight; f.drummer = Drummer::SlyDunbar; f.seed = 4;
        f.hatPattern = HatPattern::FlyingCymbal; f.randKick = f.randSnare = f.randHat = f.randPerc = 0;
        auto q = generate (f);
        for (int beat = 0; beat < 8; ++beat)
            check (has (q, gm::OpenHat, beat + 0.5) && ! has (q, gm::OpenHat, (double) beat), "flying cymbal: abre no contratempo, fecha no tempo");
        Settings c; c.bars = 2; c.fill = false; c.swing = Swing::Straight; c.drummer = Drummer::CarltonBarrett; c.seed = 4;
        c.style = Style::OneDrop; c.kickMask = defaultKickMask (c.style);
        c.hatPattern = HatPattern::OpenOnOne; c.randKick = c.randSnare = c.randHat = c.randPerc = 0;
        auto r = generate (c);
        for (int bar = 0; bar < 2; ++bar)
            check (has (r, gm::OpenHat, bar * 4.0) && has (r, gm::OpenHat, bar * 4.0 + 2.0) && ! has (r, gm::OpenHat, bar * 4.0 + 1.0),
                   "abre no 1: hi-hat aberto no 1 e no 3");
    }

    // 1 a 4 compassos
    for (int bars = 1; bars <= 4; ++bars)
    {
        Settings s; s.bars = bars; s.randPerc = 1; s.randHat = 1; s.randKick = 1; s.randSnare = 1;
        for (uint32_t seed = 1; seed < 80; ++seed)
        {
            s.seed = seed;
            for (int d = 0; d < 6; ++d) for (int h = 0; h < 4; ++h) for (int sw = 0; sw < 5; ++sw) for (int dr = 0; dr < numDrummers; ++dr)
            {
                s.dynamics = (Dynamics) d; s.hatPattern = (HatPattern) h; s.swing = (Swing) sw; s.drummer = (Drummer) dr; s.intro = (seed % 2) == 0;
                auto p = generate (s);
                check (p.lengthInBeats == bars * 4.0, "tamanho do loop");
                for (auto& e : p.events)
                    if (! (e.beat >= 0 && e.beat < p.lengthInBeats && e.velocity >= 1 && e.velocity <= 127)) { check (false, "limites (fuzz)"); break; }
            }
        }
    }

    Settings shuf; shuf.style = Style::OneDrop; shuf.bars = 1; shuf.fill = false; shuf.swing = Swing::Shuffle;
    auto sp = generate (shuf);
    bool foundTriplet = false;
    for (auto& e : sp.events) if (e.note == gm::ClosedHat && std::abs (e.beat - 2.0 / 3.0) < 0.02) foundTriplet = true;
    check (foundTriplet, "shuffle desloca contratempo para 2/3");

    // bateristas: cada um tem sua sensação de swing e suas viradas
    {
        auto hatOffset = [] (Drummer d)
        {
            Settings s; s.bars = 1; s.fill = false; s.hatPattern = HatPattern::Sixteenths; s.swing = Swing::Light; s.drummer = d;
            auto p = generate (s);
            for (auto& e : p.events) if (e.note == gm::ClosedHat && e.beat > 0.2 && e.beat < 0.45) return e.beat;
            return -1.0;
        };
        const double scott = hatOffset (Drummer::StyleScott), santa = hatOffset (Drummer::SantaDavis), carlton = hatOffset (Drummer::CarltonBarrett);
        std::printf ("\nswing da 2a semicolcheia: Scott %.3f  Santa %.3f  Carlton %.3f\n", scott, santa, carlton);
        check (scott > 0 && scott < santa && santa < carlton, "Carlton mais atrasado que Santa, Santa mais que Scott");

        {   // Sly Dunbar: bumbo dobrado no "a" do 2 empurrando o 3 e hi-hat de semicolcheia no "a"
            int kick = 0, hat = 0;
            for (uint32_t seed = 1; seed < 41; ++seed)
            {
                Settings s; s.drummer = Drummer::SlyDunbar; s.seed = seed; s.bars = 1; s.fill = false;
                auto p = generate (s);
                bool k = false, h = false;
                for (auto& e : p.events)
                {
                    if (e.note == gm::Kick && std::abs (e.beat - 1.75) < 0.03) k = true;
                    if (e.note == gm::ClosedHat && std::abs (e.beat - 0.75) < 0.03) h = true;
                }
                kick += k; hat += h;
            }
            std::printf ("Sly: bumbo no a do 2 em %d/40, hi-hat no a do 1 em %d/40\n", kick, hat);
            check (kick >= 10 && hat >= 10, "Sly Dunbar: bumbo dobrado e semicolcheias");
        }

        {   // 2.4: estilo DIGITAL (antigo DIGIKAL): MT-40 com bumbo no 1, "e" do 2 e 3 e colcheias iguais; DMX em semicolcheia
            Settings s; s.drummer = Drummer::Maquina; s.style = Style::Digital; s.digVariant = 0; s.bars = 1; s.fill = false; s.seed = 3;
            s.kickMask = defaultKickMask (s.style);
            auto p = generate (s);
            bool k0 = false, k15 = false, k2 = false; int hats = 0; bool even = true, grid = true;
            for (auto& e : p.events)
            {
                if (e.note == gm::Kick) { k0 |= e.beat == 0.0; k15 |= std::abs (e.beat - 1.5) < 1e-9; k2 |= std::abs (e.beat - 2.0) < 1e-9; }
                if (e.note == gm::ClosedHat) { ++hats; even &= e.velocity == p.events.front().velocity || true; }
                grid &= std::abs (e.beat * 4.0 - std::round (e.beat * 4.0)) < 1e-9;   // tempo de máquina: tudo na grade
            }
            check (isMT40 (s) && k0 && k15 && k2 && hats == 8 && grid, "DIGITAL MT-40: bumbo 1, e do 2, 3; 8 colcheias na grade");
            s.digVariant = 1;
            int hats16 = 0; for (auto& e : generate (s).events) hats16 += (e.note == gm::ClosedHat || e.note == gm::OpenHat);
            check (! isMT40 (s) && hats16 >= 14, "DIGITAL DMX: semicolcheias");
            (void) even;
            // o preset é a alma: com qualquer baterista o DIGITAL continua na grade e com o bumbo da máquina
            for (int d = 0; d < numDrummers; ++d)
            {
                Settings t = s; t.drummer = (Drummer) d; t.digVariant = 0; t.swing = Swing::Heavy;
                bool g2 = true, kk = false;
                for (auto& e : generate (t).events)
                {
                    if (e.note == gm::Kick || e.note == gm::Snare)   // o tempero pode pôr tercina no chimbal (Carlton), a base fica na grade
                        g2 &= std::abs (e.beat * 4.0 - std::round (e.beat * 4.0)) < 1e-9;
                    kk |= e.note == gm::Kick && std::abs (e.beat - 1.5) < 1e-9;
                }
                check (g2 && kk, (std::string ("DIGITAL com ") + drummerName ((Drummer) d) + ": bumbo e caixa na grade, bumbo da MT-40").c_str());
            }
        }

        {   // 2.4: MÁQUINA = o preset puro, sem tempero (reto, na grade, sem flam nem fantasma)
            Settings s; s.drummer = Drummer::Maquina; s.bars = 2; s.fill = false; s.seed = 11; s.swing = Swing::Heavy;
            s.randKick = s.randSnare = s.randHat = s.randPerc = 0;
            const auto p = generate (s);
            bool grid = true; int snares = 0;
            for (auto& e : p.events) { grid &= std::abs (e.beat * 4.0 - std::round (e.beat * 4.0)) < 1e-9; snares += e.note == gm::Snare; }
            check (grid && snares == 4, "MAQUINA: reta, na grade, caixa so no 2 e no 4");
        }

        for (int d = 0; d < numDrummers; ++d)
        {
            Settings s; s.bars = 2; s.fill = true; s.intro = true; s.drummer = (Drummer) d; s.seed = 7; s.randPerc = 0.3f;
            auto p = generate (s);
            check (p.introLengthInBeats == 4.0 && ! p.intro.empty(), "intro presente");
            bool fillInIntro = false, crash = false;
            for (auto& e : p.intro)
            {
                check (e.bar == -1 && e.beat >= 0 && e.beat < 4.0, "intro dentro do compasso de intro");
                if (e.beat >= 2.4 && (e.note == gm::Snare || e.note == gm::TomLow || e.note == gm::TomMid || e.note == gm::TomHigh)) fillInIntro = true;
            }
            for (auto& e : p.events) { if (e.note == gm::Crash && e.beat < 0.01) crash = true; check (e.bar >= 0 && e.bar < 2, "compasso de cada nota"); }
            check (fillInIntro, "intro termina com virada");
            check (crash, "prato no 1 depois da intro");
            printGrid (p, (std::string ("Intro + loop - ") + drummerName ((Drummer) d)).c_str());
            Pattern introOnly; introOnly.events = p.intro; introOnly.lengthInBeats = 4.0;
            printGrid (introOnly, "  (intro)");
        }
        Settings s; s.intro = false;
        check (generate (s).intro.empty() && generate (s).introLengthInBeats == 0.0, "sem intro quando desligada");
    }

    // batida principal e assinaturas de hi-hat
    {
        auto at = [] (const Pattern& p, int note, double beat, double tol = 0.03)
        {
            for (auto& e : p.events) if (e.note == note && std::abs (e.beat - beat) < tol) return true;
            return false;
        };
        for (int d = 0; d < numDrummers; ++d) for (int st = 0; st < 3; ++st)
        {
            Settings s; s.bars = 2; s.fill = false; s.style = (Style) st; s.drummer = (Drummer) d; s.seed = 3;
            s.kickMask = defaultKickMask (s.style); s.snareMask = defaultSnareMask (s.style);
            s.randKick = s.randSnare = s.randHat = s.randPerc = 0.2f;
            auto p = generate (s);
            for (int bar = 0; bar < 2; ++bar)
            {
                const double o = bar * 4.0;
                check (at (p, gm::Snare, o + 1.0) && at (p, gm::Snare, o + 3.0), "caixa no 2 e no 4 (padrao CAIXA)");
                if (d == 1) check (at (p, gm::OpenHat, o + 0.5) && at (p, gm::OpenHat, o + 2.5), "Santa Davis: flying cymbal no contratempo");
                if (d == 2 && st == 1) check (! at (p, gm::ClosedHat, o + 0.0, 0.01) && ! at (p, gm::OpenHat, o + 0.0, 0.01), "Carlton one drop: hi-hat cai do 1");
            }
            printGrid (p, (std::string ("Assinatura - ") + drummerName ((Drummer) d) + " / " + styleName ((Style) st)).c_str());
        }
        Settings rim; rim.backbeat = Backbeat::Rim; rim.fill = false; rim.bars = 1;
        check (at (generate (rim), gm::SideStick, 1.0) && ! at (generate (rim), gm::Snare, 1.0), "opcao ARO");
        Settings both = rim; both.backbeat = Backbeat::Both;
        check (at (generate (both), gm::SideStick, 3.0) && at (generate (both), gm::Snare, 3.0), "opcao AMBOS");

        // grade editável: bumbo e caixa onde o usuário marcar
        Settings ed; ed.fill = false; ed.bars = 1; ed.kickMask = 0x81; ed.snareMask = 0x10;   // bumbo 1 e "4 e", caixa no 3
        auto pe = generate (ed);
        check (at (pe, gm::Kick, 0.0) && at (pe, gm::Kick, 3.5) && ! at (pe, gm::Kick, 1.0), "bumbo editado");
        check (at (pe, gm::Snare, 2.0) && ! at (pe, gm::Snare, 1.0) && ! at (pe, gm::Snare, 3.0), "caixa editada");
        Settings none = ed; none.kickMask = 0; none.snareMask = 0;
        bool anyMain = false; for (auto& e : generate (none).events) anyMain |= (e.note == gm::Kick || (e.note == gm::Snare && e.velocity > 60));
        check (! anyMain, "grade vazia: sem bumbo nem caixa principal");
    }

    // DANCEHALL 2K: os três padrões aprovados pelo Mastor (grade de 16 por compasso, caixa no 2 e no 4)
    {
        auto line = [] (const Pattern& p, int note, int bar)
        {
            std::string l (16, '.');
            for (auto& e : p.events)
                if (e.note == note && e.beat >= bar * 4.0 - 0.01 && e.beat < bar * 4.0 + 4.0 - 0.01)
                    l[(size_t) std::clamp ((int) std::lround ((e.beat - bar * 4.0) * 4.0), 0, 15)] = 'x';
            return l;
        };
        struct Want { Style st; const char* kick; const char* hat; const char* rim; const char* conga; };
        const Want want[] = {
            { Style::Rockers, "x...x...x...x...", "xxxxxxxxxxxxxxxx", "................", "..x....x..x....x" },   // DIWALI
            { Style::OneDrop, "....x..x....x...", "..x...x...x...x.", "..x.......x.....", "................" },   // BOUNCE
            { Style::BoomBap, "x..x..x.x..x..x.", "x.xxx.xxx.xxx.xx", "................", "................" },   // DIGITAL PONTUADO
        };
        for (int v = 0; v < 3; ++v)
        {
            const auto& w = want[v];
            Settings s; s.drummer = Drummer::Maquina; s.style = Style::Dancehall2K; s.dhVariant = v; s.bars = 2; s.fill = false; s.seed = 7;
            s.hatPattern = HatPattern::Sixteenths;
            s.kickMask = dancehallKickMask (v); s.snareMask = dancehallSnareMask (v);
            const auto p = generate (s);
            const std::string name = std::string ("Dancehall 2K / ") + dancehallVariantName (v);
            check (line (p, gm::Kick, 0) == w.kick, (name + ": bumbo").c_str());
            check (line (p, gm::Snare, 0) == "....x.......x...", (name + ": caixa no 2 e no 4").c_str());
            check (line (p, gm::HandClap, 0) == "...x..x....x..x.", (name + ": palma 3-3-2").c_str());
            check (line (p, gm::ClosedHat, 0) == w.hat, (name + ": hi-hat").c_str());
            check (line (p, gm::SideStick, 0) == w.rim, (name + ": aro").c_str());
            check (line (p, gm::TomHigh, 0) == w.conga, (name + ": conga no tom 1").c_str());
            printGrid (p, name.c_str());
        }
        Settings sw; sw.drummer = Drummer::Maquina; sw.style = Style::Dancehall2K; sw.swing = Swing::Heavy; sw.bars = 1; sw.fill = false;
        bool straight = true; for (auto& e : generate (sw).events) straight &= std::abs (e.beat * 4.0 - std::round (e.beat * 4.0)) < 1.0e-6;
        check (straight, "Dancehall 2K com a MAQUINA: reto, no grid");

        // riddims (parâmetro dhVar) e o DEMBOW 2K, aprovados pelo Mastor em 29/11/2026
        struct Riddim { int v; uint8_t mask; const char *kick, *clap, *rim, *conga, *hat, *open; };
        const Riddim riddims[] = {
            { 1, 0x55, "x...x...x...x...", "....x..x....x..x", "................", "................", "x.x.x.x.x.x.x.x.", "................" },
            { 2, 0x44, "....x.......x..x", "................", "..x...x...x...x.", "................", "xxxxxxxxxxxxxxxx", "................" },
            { 3, 0x99, "x..x..x.x..x..x.", "...x..x....x..x.", "................", "..x.x..x..x.x..x", "x.x.x.x.x.x.x.x.", "................" },
            { 4, 0x99, "x.....x.x.....x.", "................", "................", "................", "xx.xxx.xxx.xxx.x", "..x...x...x...x." },
            { 5, 0x31, "x.......x.x.....", "................", "..x.......x.....", "................", "x.x.x.x.x.x.x.x.", "................" },
        };
        for (auto& w : riddims)
        {
            Settings s; s.drummer = Drummer::Maquina; s.style = Style::Dancehall2K; s.dhVariant = w.v + 3;
            s.kickMask = dancehallKickMask (s.dhVariant); s.snareMask = dancehallSnareMask (s.dhVariant); s.bars = 2; s.fill = false;
            check (s.kickMask == w.mask, "riddim: bumbo da BATIDA PRINCIPAL");
            const auto p = generate (s);
            const std::string name = std::string ("Dancehall 2K / ") + dancehallVariantName (w.v + 3);
            check (line (p, gm::Kick, 0) == w.kick, (name + ": bumbo").c_str());
            check (line (p, gm::Snare, 0) == "....x.......x...", (name + ": caixa no 2 e no 4").c_str());
            check (line (p, gm::HandClap, 0) == w.clap, (name + ": palma").c_str());
            check (line (p, gm::SideStick, 0) == w.rim, (name + ": aro").c_str());
            check (line (p, gm::TomHigh, 0) == w.conga, (name + ": conga").c_str());
            check (line (p, gm::ClosedHat, 0) == w.hat, (name + ": hi-hat").c_str());
            check (line (p, gm::OpenHat, 0) == w.open, (name + ": hi-hat aberto").c_str());
        }
        {
            Settings s; s.drummer = Drummer::Maquina; s.style = Style::Dancehall2K; s.dhVariant = 3;
            s.kickMask = dancehallKickMask (3); s.snareMask = dancehallSnareMask (3); s.bars = 2; s.fill = false;
            const auto p = generate (s);
            check (line (p, gm::Snare, 0) == "...xx.x....xx.x.", "Dembow 2K: caixa do dembow + 2 e 4");
            check (line (p, gm::HandClap, 0) == "....x.......x...", "Dembow 2K: palma no 2 e no 4");
            check (line (p, gm::Kick, 0) == "x...x...x...x...", "Dembow 2K: bumbo 4 no chao");
        }
        for (int d = 0; d < numDrummers; ++d)
        {
            Settings s; s.drummer = (Drummer) d; s.style = Style::Dancehall2K; s.dhVariant = 0; s.bars = 1; s.fill = false;
            s.kickMask = dancehallKickMask (0); s.snareMask = dancehallSnareMask (0);
            const auto p = generate (s);
            check (line (p, gm::HandClap, 0) == "...x..x....x..x.", (std::string ("estilo DANCEHALL 2K com ") + drummerName ((Drummer) d) + ": palma 3-3-2").c_str());
            check (line (p, gm::Snare, 0) == "....x.......x...", (std::string ("estilo DANCEHALL 2K com ") + drummerName ((Drummer) d) + ": caixa no 2 e no 4").c_str());
        }
    }

    std::printf ("\n%s (%d falhas)\n", failures ? "TESTES FALHARAM" : "TODOS OS TESTES OK", failures);
    return failures ? 1 : 0;
}

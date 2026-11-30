#include "PatternGenerator.h"

#include <random>
#include <algorithm>
#include <cmath>

namespace dubdrums
{

namespace
{
    constexpr double kStep = 0.25;           // semicolcheia em semínimas
    constexpr int    kStepsPerBar = 16;

    // Cada peça tem seu próprio gerador aleatório: mexer na aleatoriedade
    // do hi-hat não muda o bumbo, e a mesma semente sempre gera o mesmo groove.
    struct Rng
    {
        std::mt19937 eng;
        explicit Rng (uint32_t seed) : eng (seed) {}
        double uni()                       { return std::uniform_real_distribution<double> (0.0, 1.0) (eng); }
        double range (double a, double b)  { return a + (b - a) * uni(); }
        bool   chance (double p)           { return uni() < p; }
        int    pick (int n)                { return std::uniform_int_distribution<int> (0, n - 1) (eng); }
    };

    double swingRatio (Swing s)
    {
        switch (s)
        {
            case Swing::Light:  return 0.54;
            case Swing::Medium: return 0.58;
            case Swing::Heavy:  return 0.62;
            default:            return 0.50;
        }
    }

    bool nearly (double a, double b) { return std::abs (a - b) < 1.0e-6; }

    // Desloca as notas fora do tempo de acordo com o tipo de swing.
    // Só mexe em posições da grade de semicolcheias.
    double applySwing (double beat, Swing swing, double drummerDelta)
    {
        if (swing == Swing::Straight && drummerDelta <= 0.0)
            return beat;

        const double whole = std::floor (beat);
        const double frac  = beat - whole;

        if (swing == Swing::Shuffle)
        {
            // sensação de tercina: o contratempo vai para 2/3 do tempo
            if (nearly (frac, 0.25)) return whole + 1.0 / 3.0;
            if (nearly (frac, 0.50)) return whole + 2.0 / 3.0;
            if (nearly (frac, 0.75)) return whole + 5.0 / 6.0;
            return beat;
        }

        // swing de semicolcheia: a 2ª semicolcheia de cada colcheia atrasa
        const double r = std::clamp (swingRatio (swing) + drummerDelta, 0.5, 0.67);
        if (nearly (frac, 0.25)) return whole + 0.5 * r;
        if (nearly (frac, 0.75)) return whole + 0.5 + 0.5 * r;
        return beat;
    }

    // Como cada baterista "senta" no groove
    struct Feel
    {
        double swingDelta;      // soma na proporção do swing (0.5 = reto)
        double late[4];         // microtempo fixo por peça (bumbo, caixa, hi-hat, tons), em semínimas
        double hatOrnaments;    // multiplica os enfeites de semicolcheia no hi-hat
        double hatOrnamentBase; // enfeites mesmo com aleatoriedade zero
        double openHat;         // chance extra de hi-hat aberto no contratempo
        double ghosts;          // multiplica as ghost notes da caixa
    };

    Feel feelOf (Drummer d)
    {
        switch (d)
        {
            // Roots Radics: reto, empurrando um pouquinho, aro seco, hi-hat aberto "latindo"
            case Drummer::StyleScott:     return { -0.02, { 0.000, -0.004, -0.004, 0.000 }, 1.0, 0.00, 0.10, 0.7 };
            // Soul Syndicate: mais balanço, muitos enfeites e ghost notes
            case Drummer::SantaDavis:     return {  0.02, { 0.000,  0.006,  0.000, 0.004 }, 1.7, 0.06, 0.05, 1.4 };
            // Wailers: atrás do tempo, balanço de tercina, hi-hat econômico
            case Drummer::CarltonBarrett: return {  0.04, { 0.006,  0.018,  0.006, 0.010 }, 0.6, 0.00, 0.00, 1.2 };
            // Sly & Robbie: rockers em cima do tempo (até um tiquinho na frente), hi-hat de semicolcheia
            case Drummer::SlyDunbar:      return {  0.00, {-0.003, -0.005, -0.002, -0.003 }, 1.3, 0.05, 0.08, 0.9 };
            // máquina: sem balanço, sem enfeites, sem ghost notes
            case Drummer::Digikal:        return {  0.00, { 0.000,  0.000,  0.000, 0.000 }, 0.0, 0.00, 0.00, 0.0 };
            // dancehall anos 2000 (MPC / Triton): reto e no grid, sem enfeites nem ghost notes de caixa
            case Drummer::Dancehall2K:    return {  0.00, { 0.000,  0.000,  0.000, 0.000 }, 0.0, 0.00, 0.00, 0.0 };
        }
        return { 0.0, { 0, 0, 0, 0 }, 1.0, 0.0, 0.0, 1.0 };
    }

    struct Builder
    {
        const Settings& s;
        std::vector<NoteEvent> ev;
        std::vector<std::pair<double, double>> fills;   // trechos de virada [de, até): rufos e flams ali são de propósito

        void add (double beat, int note, int vel, double len = 0.1)
        {
            ev.push_back ({ beat, len, note, std::clamp (vel, 1, 127), (int) std::floor (beat / 4.0) });
        }

        bool has (double beat, int note) const
        {
            for (auto& e : ev)
                if (e.note == note && nearly (e.beat, beat))
                    return true;
            return false;
        }

        void removeRange (double from, double to, std::initializer_list<int> notes)
        {
            ev.erase (std::remove_if (ev.begin(), ev.end(), [&] (const NoteEvent& e)
            {
                if (e.beat < from - 1.0e-6 || e.beat >= to - 1.0e-6) return false;
                for (int n : notes) if (e.note == n) return true;
                return false;
            }), ev.end());
        }
    };

    double barStart (int bar) { return bar * 4.0; }
    double stepPos (int bar, int step) { return barStart (bar) + step * kStep; }

    // ---------------------------------------------------------------- BUMBO
    bool maskHas (uint8_t mask, int eighth) { return (mask >> eighth) & 1; }

    void buildKick (Builder& b, Rng& rng)
    {
        const auto& s = b.s;
        const double r = s.randKick;

        for (int bar = 0; bar < s.bars; ++bar)
        {
            // bumbo principal: as colcheias marcadas na BATIDA PRINCIPAL
            for (int e8 = 0; e8 < 8; ++e8)
                if (maskHas (s.kickMask, e8))
                {
                    const bool onBeat = e8 % 2 == 0;
                    b.add (stepPos (bar, e8 * 2), gm::Kick, onBeat ? (e8 == 0 ? 114 : 110) : 100);
                }

            // notas de passagem, no jeito de cada estilo (só onde não há bumbo marcado)
            const double busy = s.drummer == Drummer::CarltonBarrett ? 0.5 : s.drummer == Drummer::StyleScott ? 0.7
                              : (s.drummer == Drummer::Digikal || s.drummer == Drummer::Dancehall2K) ? 0.0 : 1.0;
            auto pickup = [&] (int st, double p, int vel)
            {
                if (st % 2 == 0 && maskHas (s.kickMask, st / 2)) return;
                if (rng.chance (p * busy)) b.add (stepPos (bar, st), gm::Kick, vel);
            };
            switch (s.style)
            {
                case Style::Rockers:
                    for (int st : { 3, 7, 11, 15 }) pickup (st, r * 0.22, 76);
                    break;
                case Style::OneDrop:
                    pickup (15, r * 0.18, 78);
                    pickup (7, r * 0.10, 70);
                    break;
                case Style::BoomBap:
                    // bumbos "sujos" de MPC: semicolcheia antes da caixa e no fim do compasso
                    for (int st : { 7, 10, 15 }) pickup (st, r * 0.30, 88);
                    break;
                case Style::Dembow:
                case Style::Dancehall2K:
                    break;   // dembow: o bumbo é só o quatro no chão (o DANCEHALL 2K nem passa por aqui)
            }

            // DANCEHALL 2K: as semicolcheias do padrão de cada estilo (o resto vem da BATIDA PRINCIPAL)
            if (s.drummer == Drummer::Dancehall2K)
            {
                auto dh = [&] (int st, double p, int vel)
                {
                    if (! b.has (stepPos (bar, st), gm::Kick) && rng.chance (p)) b.add (stepPos (bar, st), gm::Kick, vel);
                };
                switch (s.style)
                {
                    case Style::Rockers: dh (15, r * 0.30, 92); break;                 // DIWALI: às vezes um bumbo no "a" do 4
                    case Style::OneDrop: dh (7, 1.0, 100); dh (15, r * 0.25, 88); break; // BOUNCE: empurrão no "a" do 2
                    case Style::BoomBap: dh (3, 1.0, 104); dh (11, 1.0, 104); break;    // DIGITAL PONTUADO: 3-3-2 nos dois meios
                    case Style::Dembow:
                    case Style::Dancehall2K: break;
                }
                continue;
            }

            // assinatura de bumbo do baterista (fora do Boom Bap e do Dembow, que são de máquina)
            if (s.style == Style::BoomBap || s.style == Style::Dembow) continue;
            auto extra = [&] (int st, double p, int vel)
            {
                if (st % 2 == 0 && maskHas (s.kickMask, st / 2)) return;
                if (! b.has (stepPos (bar, st), gm::Kick) && rng.chance (p)) b.add (stepPos (bar, st), gm::Kick, vel);
            };
            switch (s.drummer)
            {
                case Drummer::SlyDunbar:
                    // o bumbo dobrado do rockers: semicolcheia no "a" do 2 empurrando o 3
                    extra (7, 0.30 + r * 0.40, 86);
                    extra (15, 0.10 + r * 0.25, 78);
                    break;
                case Drummer::SantaDavis:
                    // bumbo de soul de Filadélfia: semicolcheia "funky" no fim do 3
                    extra (11, 0.15 + r * 0.30, 80);
                    break;
                case Drummer::StyleScott:
                    // rub-a-dub dos Roots Radics: às vezes um bumbo no "e" do 4 chamando o 1
                    extra (14, 0.08 + r * 0.20, 82);
                    break;
                case Drummer::CarltonBarrett:
                    break;   // bumbo econômico: só a BATIDA PRINCIPAL
                case Drummer::Digikal:
                    if (isMT40 (s)) extra (6, 1.0, 104);            // MT-40 "Rock": bumbo também no "e" do 2
                    else            extra (7, 0.5 + r * 0.4, 100);  // DMX: semicolcheia empurrando o 3
                    break;
                case Drummer::Dancehall2K:
                    break;   // tratado acima
            }
        }
    }

    // ---------------------------------------------------------------- CAIXA / ARO
    void addBackbeat (Builder& b, double pos, Backbeat bb, int vel)
    {
        switch (bb)
        {
            case Backbeat::Snare: b.add (pos, gm::Snare, vel); break;
            case Backbeat::Rim:   b.add (pos, gm::SideStick, vel - 4); break;
            case Backbeat::Both:  b.add (pos, gm::SideStick, vel - 10); b.add (pos, gm::Snare, vel - 2); break;
        }
    }

    void buildSnare (Builder& b, Rng& rng)
    {
        const auto& s = b.s;
        const double r = s.randSnare;

        // caixa principal: as colcheias marcadas na BATIDA PRINCIPAL (padrão: 2 e 4)
        std::vector<int> backbeats;
        for (int e8 = 0; e8 < 8; ++e8)
            if (maskHas (s.snareMask, e8)) backbeats.push_back (e8 * 2);

        for (int bar = 0; bar < s.bars; ++bar)
        {
            const bool lastBar = (bar == s.bars - 1);

            for (int st : backbeats)
            {
                // no compasso final, às vezes a caixa vem "cheia" com flam
                if (! s.strict && lastBar && s.bars > 1 && ! backbeats.empty() && st == backbeats.back() && s.drummer != Drummer::Digikal && s.drummer != Drummer::Dancehall2K && rng.chance (r * 0.5))
                {
                    b.add (stepPos (bar, st) - 0.03, gm::Snare, 60);
                    b.add (stepPos (bar, st), gm::Snare, 114);
                }
                else
                {
                    addBackbeat (b, stepPos (bar, st), s.backbeat, 110);
                }
            }

            // DEMBOW (Steely & Clevie, Poco Man Jam / Fish Market): caixa no "a" do 1 e no "e" do 2,
            // repetida no 3 e no 4 (boom-ch-boom-chick), com rufos de caixa em semicolcheia
            if (s.style == Style::Dembow)
            {
                for (int st : { 3, 6, 11, 14 })
                    addBackbeat (b, stepPos (bar, st), s.backbeat, (st == 3 || st == 11) ? 104 : 96);
                // DANCEHALL 2K no DEMBOW ("DEMBOW 2K"): a palma marca o 2 e o 4 por cima da figura do dembow
                if (s.drummer == Drummer::Dancehall2K)
                    for (int st : { 4, 12 })
                        b.add (stepPos (bar, st), gm::HandClap, 108, 0.0625);
                if (s.strict) continue;
                if ((lastBar && s.bars > 1) || rng.chance (0.20 + r * 0.40))
                    for (int st : { 12, 13, 15 })
                        if (! b.has (stepPos (bar, st), gm::Snare)) b.add (stepPos (bar, st), gm::Snare, (int) rng.range (64, 84));
                continue;
            }

            // DANCEHALL 2K: a palma no 3-3-2 por cima da caixa no 2 e no 4 (é a figura do estilo: fica até no modo
            // "de livro"); no BOUNCE (One Drop) o aro cutuca o "&" do 1 e do 3
            if (s.drummer == Drummer::Dancehall2K)
            {
                for (int st : { 3, 6, 11, 14 })
                    b.add (stepPos (bar, st), gm::HandClap, (st == 3 || st == 11) ? 104 : 96, 0.0625);
                if (s.style == Style::OneDrop)
                    for (int st : { 2, 10 }) b.add (stepPos (bar, st), gm::SideStick, 84, 0.0625);
                if (s.strict) continue;
                // ghost da palma no "a" do 4, chamando o compasso seguinte
                if (! lastBar && rng.chance (r * 0.35)) b.add (stepPos (bar, 15), gm::HandClap, (int) rng.range (52, 70), 0.0625);
                continue;
            }

            if (s.strict) continue;   // reggae de livro: só a batida principal

            // ghost notes (longe da batida principal)
            const double ghost = feelOf (s.drummer).ghosts;
            for (int st : { 3, 6, 7, 11, 14, 15 })
            {
                bool nearBackbeat = false;
                for (int bb : backbeats) nearBackbeat |= std::abs (st - bb) <= 1;
                if (! nearBackbeat && rng.chance (r * 0.30 * ghost))
                    b.add (stepPos (bar, st), gm::Snare, (int) rng.range (26, 44));
            }

            // boom bap: ghost notes de caixa mais presentes, em semicolcheia
            if (s.style == Style::BoomBap)
                for (int st : { 7, 9, 15 })
                    if (rng.chance (0.15 + r * 0.35)) b.add (stepPos (bar, st), gm::Snare, (int) rng.range (34, 52));
            if (s.style == Style::BoomBap || (s.machine && s.drummer != Drummer::Digikal)) continue;

            // assinatura de caixa do baterista
            switch (s.drummer)
            {
                case Drummer::CarltonBarrett:
                    // ghost na última nota da tercina, "puxando" a batida principal
                    for (int st : backbeats)
                        if (st > 0 && rng.chance (0.22 + r * 0.40))
                            b.add (stepPos (bar, st) - 1.0 / 3.0, gm::Snare, (int) rng.range (30, 44));
                    break;
                case Drummer::SantaDavis:
                    // flam na caixa do 4
                    if (! backbeats.empty() && rng.chance (0.20 + r * 0.40))
                        b.add (stepPos (bar, backbeats.back()) - 0.03, gm::Snare, 54);
                    break;
                case Drummer::StyleScott:
                    // estalo extra no "a" do 4, entrando no compasso seguinte
                    if (! lastBar && rng.chance (0.10 + r * 0.25))
                        b.add (stepPos (bar, 15), gm::Snare, 84);
                    break;
                case Drummer::Digikal:
                    // DMX: caixa dobrada com o aro (o "clap" do dancehall dos anos 80)
                    if (! isMT40 (s))
                        for (int st : backbeats) if (! b.has (stepPos (bar, st), gm::SideStick)) b.add (stepPos (bar, st), gm::SideStick, 96);
                    break;
                case Drummer::SlyDunbar:
                    // arrasto (drag) de duas notas antes da caixa e um "chip" de aro no "e" do 4
                    if (! backbeats.empty() && rng.chance (0.15 + r * 0.35))
                    {
                        const double at = stepPos (bar, backbeats.front());
                        b.add (at - 0.0625, gm::Snare, 40);
                        b.add (at - 0.03125, gm::Snare, 46);
                    }
                    if (rng.chance (0.12 + r * 0.30))
                        b.add (stepPos (bar, 14), gm::SideStick, 78);
                    break;
                case Drummer::Dancehall2K:
                    break;   // tratado acima
            }
        }
    }

    // ---------------------------------------------------------------- HI-HAT
    // Assinatura de hi-hat de cada baterista, aplicada por cima da figura escolhida
    bool isHat (int n) { return n == gm::ClosedHat || n == gm::OpenHat || n == gm::PedalHat; }

    void hatSignature (Builder& b, int bar, Rng& rng, double r)
    {
        const auto& s = b.s;
        const double t0 = barStart (bar);
        auto removeHats = [&] (double from, double to) { b.removeRange (t0 + from, t0 + to, { gm::ClosedHat, gm::OpenHat, gm::PedalHat }); };
        auto hatAt = [&] (double beat)
        {
            for (auto& e : b.ev) if (isHat (e.note) && nearly (e.beat, t0 + beat)) return true;
            return false;
        };

        // figuras de hi-hat que já são a assinatura de quem as criou: nada por cima
        if (s.hatPattern == HatPattern::FlyingCymbal || s.hatPattern == HatPattern::OpenOnOne)
            return;

        if (s.hatPattern == HatPattern::Triplets)
        {
            // Carlton: acento na última nota da tercina, puxando para o tempo seguinte
            if (s.drummer == Drummer::CarltonBarrett)
                for (auto& e : b.ev)
                    if (isHat (e.note) && e.beat >= t0 && e.beat < t0 + 4.0
                        && nearly (e.beat - std::floor (e.beat), 2.0 / 3.0))
                        e.velocity = std::min (127, e.velocity + 18);
            return;
        }

        switch (s.drummer)
        {
            case Drummer::CarltonBarrett:
            {
                // tercina "quebrada": em alguns tempos o hi-hat vira tercina (cheia ou só 1ª e 3ª nota)
                for (int beat : { 1, 2 })
                {
                    const double p = beat == 1 ? 0.40 + r * 0.40 : 0.20 + r * 0.30;
                    if (! rng.chance (p)) continue;
                    removeHats (beat, beat + 1.0);
                    const bool full = rng.chance (0.5);
                    b.add (t0 + beat, gm::ClosedHat, 72);
                    if (full) b.add (t0 + beat + 1.0 / 3.0, gm::ClosedHat, 54);
                    b.add (t0 + beat + 2.0 / 3.0, gm::ClosedHat, 88);   // acento puxando o tempo seguinte
                }
                // no one drop o hi-hat também "cai" do 1, como o bumbo
                if (s.style == Style::OneDrop)
                    removeHats (0.0, 0.01);
                // hi-hat aberto na última colcheia, levando ao compasso seguinte
                if (rng.chance (0.80 + r * 0.15))
                {
                    removeHats (3.5, 4.0);
                    b.add (t0 + 3.5, gm::OpenHat, 92, 0.45);
                }
                break;
            }

            case Drummer::SantaDavis:
            {
                // "flying cymbal": o hi-hat abre no contratempo de cada tempo ("tsss")
                // e o pé fecha no tempo seguinte ("chk"), com semicolcheias leves no meio
                for (int st = 1; st < kStepsPerBar; st += 2)
                    if (! hatAt (st * kStep) && rng.chance (0.45 + r * 0.30))
                        b.add (t0 + st * kStep, gm::ClosedHat, (int) rng.range (32, 44));
                for (double beat : { 0.0, 1.0, 2.0, 3.0 })
                {
                    removeHats (beat + 0.5, beat + 0.75);
                    b.add (t0 + beat + 0.5, gm::OpenHat, 100, 0.40);
                    if (! hatAt (beat)) b.add (t0 + beat, gm::ClosedHat, 60);   // o pé fecha
                }
                break;
            }

            case Drummer::Digikal:
            {
                removeHats (0.0, 4.0);
                if (isMT40 (s))
                {
                    // MT-40: colcheias fechadas, todas iguais (a caixinha não tem dinâmica)
                    for (int e8 = 0; e8 < 8; ++e8) b.add (t0 + e8 * 0.5, gm::ClosedHat, 90);
                }
                else
                {
                    // DMX: semicolcheias com acento no contratempo e hi-hat aberto no "e" do 4
                    for (int st = 0; st < kStepsPerBar; ++st)
                    {
                        if (st == 14 && rng.chance (0.6 + r * 0.3)) { b.add (t0 + st * kStep, gm::OpenHat, 100, 0.22); ++st; continue; }
                        b.add (t0 + st * kStep, gm::ClosedHat, st % 4 == 2 ? 104 : (st % 4 == 0 ? 80 : 60));
                    }
                }
                break;
            }

            case Drummer::Dancehall2K:
            {
                // DIWALI (e Dembow): semicolcheias com acento no "&"; BOUNCE: só o "&" de cada tempo;
                // DIGITAL PONTUADO: tudo menos o "e" (x.xx). Hi-hat aberto no "&" do 4 do último compasso.
                removeHats (0.0, 4.0);
                const bool lastBar = bar == s.bars - 1;
                for (int st = 0; st < kStepsPerBar; ++st)
                {
                    if (s.style == Style::OneDrop && st % 4 != 2) continue;
                    if (s.style == Style::BoomBap && st % 4 == 1) continue;
                    const int vel = st % 4 == 2 ? 100 : (st % 4 == 0 ? 72 : 52);
                    if (st == 14 && s.style != Style::OneDrop && (lastBar || rng.chance (r * 0.4)))
                    {
                        b.add (t0 + st * kStep, gm::OpenHat, 98, 0.22);
                        ++st;   // deixa o aberto soar
                        continue;
                    }
                    b.add (t0 + st * kStep, gm::ClosedHat, vel, 0.0625);
                }
                break;
            }

            case Drummer::SlyDunbar:
            {
                // semicolcheias "andando": acento no contratempo, o "a" de cada tempo leve antecipando,
                // e um "swish" curto de hi-hat aberto no "e" do 1 e do 3, entrando na caixa
                for (auto& e : b.ev)
                {
                    if (! isHat (e.note) || e.beat < t0 || e.beat >= t0 + 4.0) continue;
                    const double frac = e.beat - std::floor (e.beat);
                    if (nearly (frac, 0.5))       e.velocity = 100;
                    else if (nearly (frac, 0.0))  e.velocity = 72;
                    else                          e.velocity = 46;
                }
                for (int st = 3; st < kStepsPerBar; st += 4)
                    if (! hatAt (st * kStep) && rng.chance (0.45 + r * 0.35))
                        b.add (t0 + st * kStep, gm::ClosedHat, (int) rng.range (40, 52));
                for (double beat : { 0.5, 2.5 })
                    if (rng.chance (0.35 + r * 0.35))
                    {
                        removeHats (beat, beat + 0.26);
                        b.add (t0 + beat, gm::OpenHat, 96, 0.14);
                    }
                for (double beat : { 1.5, 3.5 })
                    if (! hatAt (beat)) b.add (t0 + beat, gm::ClosedHat, 100);
                break;
            }

            case Drummer::StyleScott:
            {
                // disciplinado: acento forte no contratempo, tempos leves, quase sem enfeite
                for (auto& e : b.ev)
                {
                    if (! isHat (e.note) || e.beat < t0 || e.beat >= t0 + 4.0) continue;
                    const double frac = e.beat - std::floor (e.beat);
                    if (nearly (frac, 0.5))       e.velocity = 104;
                    else if (nearly (frac, 0.0))  e.velocity = 56;
                    else                          e.velocity = 38;
                }
                b.ev.erase (std::remove_if (b.ev.begin(), b.ev.end(), [&] (const NoteEvent& e)
                {
                    if (! isHat (e.note) || e.beat < t0 || e.beat >= t0 + 4.0) return false;
                    const double frac = e.beat - std::floor (e.beat);
                    const bool sixteenth = nearly (frac, 0.25) || nearly (frac, 0.75);
                    return sixteenth && s.hatPattern != HatPattern::Sixteenths && rng.chance (0.7);
                }), b.ev.end());
                for (double beat : { 0.5, 1.5, 2.5, 3.5 })
                    if (! hatAt (beat)) b.add (t0 + beat, gm::ClosedHat, 104);
                // latido curto do hi-hat aberto no "e" do 4
                if (rng.chance (0.30 + r * 0.30))
                {
                    removeHats (3.5, 3.76);
                    b.add (t0 + 3.5, gm::OpenHat, 106, 0.14);
                }
                break;
            }
        }
    }

    void buildHats (Builder& b, Rng& rng)
    {
        const auto& s = b.s;
        const double r = s.randHat;
        const Feel feel = feelOf (s.drummer);
        const double orn = feel.hatOrnamentBase + r * feel.hatOrnaments;

        for (int bar = 0; bar < s.bars; ++bar)
        {
            if (s.hatPattern == HatPattern::Triplets)
            {
                for (int beat = 0; beat < 4; ++beat)
                    for (int k = 0; k < 3; ++k)
                    {
                        if (k > 0 && rng.chance (r * 0.12)) continue;
                        const double pos = barStart (bar) + beat + k / 3.0;
                        const int vel = (k == 0) ? 88 : (k == 2 ? 70 : 56);
                        const bool open = (k == 2 && rng.chance (r * 0.12));
                        b.add (pos, open ? gm::OpenHat : gm::ClosedHat, vel, open ? 0.25 : 0.1);
                    }
                hatSignature (b, bar, rng, r);
                continue;
            }

            if (s.hatPattern == HatPattern::FlyingCymbal)
            {
                // FLYING CYMBAL (Santa Davis / Bunny Lee, 1974): o hi-hat abre no contratempo de cada
                // tempo ("tsss"), junto com a guitarra, e o pé fecha no tempo; semicolcheias leves no meio
                const double t0 = barStart (bar);
                for (int beat = 0; beat < 4; ++beat)
                {
                    b.add (t0 + beat, gm::ClosedHat, beat % 2 == 0 ? 62 : 56);
                    for (double q : { 0.25, 0.75 })
                        if (rng.chance (0.30 + r * 0.30)) b.add (t0 + beat + q, gm::ClosedHat, (int) rng.range (30, 42));
                    b.add (t0 + beat + 0.5, gm::OpenHat, 100, 0.22);
                }
                continue;
            }

            if (s.hatPattern == HatPattern::OpenOnOne)
            {
                // Carlton Barrett em Get Up Stand Up: hi-hat de ride de jazz, abre no 1 (e no 3)
                // e fecha na colcheia seguinte; as outras colcheias fechadas, com tercina de enfeite
                const double t0 = barStart (bar);
                for (int e8 = 0; e8 < 8; ++e8)
                {
                    const double at = t0 + e8 * 0.5;
                    if (e8 == 0 || e8 == 4) { b.add (at, gm::OpenHat, 96, 0.45); continue; }
                    b.add (at, gm::ClosedHat, (e8 == 1 || e8 == 5) ? 64 : (e8 % 2 == 0 ? 80 : 70));
                }
                for (int beat : { 1, 3 })
                    if (rng.chance (orn * 0.30))
                        b.add (t0 + beat + 2.0 / 3.0, gm::ClosedHat, (int) rng.range (44, 58));
                continue;
            }

            bool skipNext = false;
            for (int st = 0; st < kStepsPerBar; ++st)
            {
                if (skipNext) { skipNext = false; continue; }

                const bool onBeat   = (st % 4 == 0);
                const bool offEight = (st % 4 == 2);
                const bool sixteen  = (st % 2 == 1);

                bool play = false;
                int  vel  = 0;

                switch (s.hatPattern)
                {
                    case HatPattern::Eighths:
                        play = ! sixteen;
                        vel  = onBeat ? 88 : 72;
                        if (sixteen && rng.chance (orn * 0.18)) { play = true; vel = 46; } // enfeite
                        break;

                    case HatPattern::Sixteenths:
                        play = true;
                        vel  = onBeat ? 90 : (offEight ? 74 : 56);
                        break;

                    case HatPattern::Offbeat:
                        play = offEight;
                        vel  = 94;
                        if (sixteen && rng.chance (orn * 0.15)) { play = true; vel = 48; }
                        break;

                    case HatPattern::Triplets:
                    case HatPattern::FlyingCymbal:
                    case HatPattern::OpenOnOne:
                        break;
                }

                if (! play) continue;

                // pode "esquecer" algumas notas fora do tempo
                if (! onBeat && rng.chance (r * 0.10)) continue;

                // hi-hat aberto em alguns contratempos
                bool open = false;
                if (offEight)
                {
                    const double baseOpen = (s.hatPattern == HatPattern::Offbeat && st == 14) ? 0.35 : 0.0;
                    open = rng.chance (baseOpen + feel.openHat * 0.5 + r * 0.10);
                }

                if (open)
                {
                    b.add (stepPos (bar, st), gm::OpenHat, vel + 4, 0.22);
                    skipNext = true; // deixa o aberto soar
                }
                else
                {
                    b.add (stepPos (bar, st), gm::ClosedHat, vel);
                }
            }

            hatSignature (b, bar, rng, r);
        }
    }

    // ---------------------------------------------------------------- VIRADAS
    struct Hit { double beat; int note; int vel; };   // beat: posição dentro do compasso (0..4)
    using Fill = std::vector<Hit>;

    // Viradas características de cada baterista (sempre resolvendo no "1" seguinte)
    const std::vector<Fill>& fillsOf (Drummer d)
    {
        static const std::vector<Fill> scott =
        {
            // aro estalado e tons em semicolcheia
            { {3.0, gm::Snare, 110}, {3.25, gm::Snare, 72}, {3.5, gm::TomMid, 100}, {3.75, gm::TomLow, 110} },
            // estalos sincopados de caixa (Roots Radics)
            { {2.75, gm::Snare, 106}, {3.25, gm::Snare, 110}, {3.5, gm::Snare, 76}, {3.75, gm::TomLow, 112} },
            // tons descendo em semicolcheia
            { {3.0, gm::TomHigh, 100}, {3.25, gm::TomHigh, 88}, {3.5, gm::TomMid, 102}, {3.75, gm::TomLow, 114} },
        };
        static const std::vector<Fill> santa =
        {
            // rufo de fusas em crescendo
            { {3.0, gm::Snare, 50}, {3.125, gm::Snare, 58}, {3.25, gm::Snare, 66}, {3.375, gm::Snare, 74},
              {3.5, gm::Snare, 82}, {3.625, gm::Snare, 92}, {3.75, gm::Snare, 102}, {3.875, gm::Snare, 114} },
            // semicolcheias misturando caixa e tons
            { {2.5, gm::Snare, 80}, {2.75, gm::Snare, 70}, {3.0, gm::TomHigh, 96}, {3.25, gm::TomHigh, 86},
              {3.5, gm::TomMid, 100}, {3.75, gm::TomLow, 112} },
            // flams em sequência
            { {2.97, gm::Snare, 50}, {3.0, gm::Snare, 104}, {3.47, gm::Snare, 50}, {3.5, gm::Snare, 108}, {3.75, gm::TomLow, 110} },
        };
        static const std::vector<Fill> carlton =
        {
            // rufo em tercina no 4, com flam
            { {2.97, gm::Snare, 48}, {3.0, gm::Snare, 72}, {3.333, gm::Snare, 86}, {3.667, gm::Snare, 102} },
            // tercinas nos tons
            { {3.0, gm::TomHigh, 92}, {3.333, gm::TomHigh, 84}, {3.667, gm::TomMid, 100} },
            // entrada do one drop: caixa do "e" do 3 até o surdo
            { {2.667, gm::Snare, 60}, {2.97, gm::Snare, 48}, {3.0, gm::Snare, 84}, {3.333, gm::TomMid, 92}, {3.667, gm::TomLow, 106} },
        };
        static const std::vector<Fill> sly =
        {
            // arrasto na caixa e syndrum "pew" no tom agudo
            { {3.0, gm::Snare, 104}, {3.125, gm::Snare, 58}, {3.25, gm::Snare, 106}, {3.5, gm::TomHigh, 112}, {3.75, gm::TomHigh, 116} },
            // rufo de semicolcheias com acento no aro, resolvendo no surdo
            { {2.5, gm::Snare, 70}, {2.75, gm::Snare, 78}, {3.0, gm::SideStick, 104}, {3.25, gm::Snare, 88},
              {3.5, gm::Snare, 96}, {3.625, gm::Snare, 70}, {3.75, gm::TomLow, 114} },
            // toques duplos "militantes" na caixa e nos tons
            { {3.0, gm::Snare, 100}, {3.125, gm::Snare, 76}, {3.5, gm::TomMid, 104}, {3.625, gm::TomMid, 80}, {3.75, gm::TomLow, 114} },
        };
        static const std::vector<Fill> digikal =
        {
            // botão FILL do MT-40: semicolcheias de caixa até o 1
            { {3.0, gm::Snare, 100}, {3.25, gm::Snare, 100}, {3.5, gm::Snare, 100}, {3.75, gm::Snare, 100} },
            // FILL do MT-40 no bumbo
            { {3.0, gm::Kick, 100}, {3.25, gm::Kick, 100}, {3.5, gm::Kick, 100}, {3.75, gm::Kick, 100} },
            // DMX: tons descendo em semicolcheia
            { {3.0, gm::TomHigh, 110}, {3.25, gm::TomHigh, 100}, {3.5, gm::TomMid, 110}, {3.75, gm::TomLow, 118} },
        };
        static const std::vector<Fill> dancehall =
        {
            // palma em semicolcheias até o 1
            { {3.0, gm::HandClap, 92}, {3.25, gm::HandClap, 98}, {3.5, gm::HandClap, 106}, {3.75, gm::HandClap, 114} },
            // rufo de caixa em semicolcheias, crescendo
            { {3.0, gm::Snare, 84}, {3.25, gm::Snare, 94}, {3.5, gm::Snare, 104}, {3.75, gm::Snare, 116} },
            // palma no 3-3-2 com a caixa no fim
            { {2.75, gm::HandClap, 100}, {3.25, gm::HandClap, 104}, {3.5, gm::Snare, 108}, {3.75, gm::Snare, 116} },
        };
        switch (d)
        {
            case Drummer::Dancehall2K: return dancehall;
            case Drummer::StyleScott: return scott;
            case Drummer::SantaDavis: return santa;
            case Drummer::SlyDunbar:  return sly;
            case Drummer::Digikal:    return digikal;
            default:                  return carlton;
        }
    }

    // Coloca uma virada no compasso `bar` do builder. Devolve onde ela começa.
    double placeFill (Builder& b, int bar, Rng& rng, double r)
    {
        const auto& all = fillsOf (b.s.drummer);
        Fill f = all[(size_t) rng.pick ((int) all.size())];
        if (b.s.drummer == Drummer::Digikal)
            f = isMT40 (b.s) ? all[(size_t) rng.pick (2)] : all[2];

        // virada longa: começa meio tempo antes (a máquina não improvisa)
        if (b.s.drummer != Drummer::Digikal && rng.chance (0.20 + r * 0.5))
            f.insert (f.begin(), { 2.5, gm::Snare, 66 });

        double first = 4.0;
        for (auto& h : f) first = std::min (first, h.beat);
        const double from = barStart (bar) + std::floor (first * 4.0 - 1.0e-6) / 4.0;

        b.removeRange (from, barStart (bar + 1),
                       { gm::ClosedHat, gm::OpenHat, gm::Snare, gm::SideStick, gm::HandClap, gm::TomHigh, gm::TomMid, gm::TomLow });
        b.fills.push_back ({ from, barStart (bar + 1) });

        for (size_t i = 0; i < f.size(); ++i)
        {
            const auto& h = f[i];
            if (b.s.drummer == Drummer::Digikal) { b.add (barStart (bar) + h.beat, h.note, h.vel); continue; }
            if (i > 0 && i + 1 < f.size() && rng.chance (r * 0.12)) continue; // deixa um buraco
            b.add (barStart (bar) + h.beat, h.note, h.vel + (int) rng.range (-6, 6));
        }
        return from;
    }

    void buildPerc (Builder& b, Rng& rng)
    {
        const auto& s = b.s;
        const double r = s.randPerc;

        // tons soltos entrando no 3 (bem comum no one drop)
        for (int bar = 0; bar < s.bars; ++bar)
        {
            const bool fillBar = s.fill && bar == s.bars - 1;
            if (! fillBar && s.drummer != Drummer::Digikal && s.drummer != Drummer::Dancehall2K && rng.chance (r * 0.30))
            {
                b.add (stepPos (bar, 6), gm::TomHigh, (int) rng.range (70, 90));
                if (rng.chance (0.5)) b.add (stepPos (bar, 7), gm::TomMid, (int) rng.range (70, 90));
            }
        }

        // Sly Dunbar: o syndrum "pew" no "a" do 4 de alguns compassos
        if (s.drummer == Drummer::SlyDunbar && ! s.machine && s.drummer != Drummer::Digikal)
            for (int bar = 0; bar < s.bars; ++bar)
                if (! (s.fill && bar == s.bars - 1) && rng.chance (0.10 + r * 0.35))
                    b.add (stepPos (bar, 15), gm::TomHigh, (int) rng.range (96, 112));

        // DANCEHALL 2K / DIWALI: a conga do take original do Lenky, no tom 1
        if (s.drummer == Drummer::Dancehall2K && s.style == Style::Rockers)
            for (int bar = 0; bar < s.bars; ++bar)
                for (int st : { 2, 7, 10, 15 })
                    b.add (stepPos (bar, st), gm::TomHigh, st == 2 || st == 10 ? 82 : 72, 0.0625);

        if (s.fill)
            placeFill (b, s.bars - 1, rng, r);

        // prato no "1" do loop, resolvendo a virada (ou a introdução)
        if (s.fill || s.intro)
            b.add (0.0, gm::Crash, 104, 1.0);
    }

    // Introdução: um compasso com a contagem no hi-hat e a virada do baterista no fim
    void buildIntro (Builder& b, Rng& rng)
    {
        const double from = placeFill (b, 0, rng, b.s.randPerc);
        for (int beat = 0; beat < 4; ++beat)
            if (beat + 0.001 < from)
                b.add ((double) beat, gm::ClosedHat, beat == 0 ? 70 : 58);
    }

    // ---------------------------------------------------------------- DINÂMICA
    double dynamicsScale (const Settings& s, double beat, double loopLen)
    {
        const int bar = (int) (beat / 4.0);
        switch (s.dynamics)
        {
            case Dynamics::Soft:      return 0.62;
            case Dynamics::Medium:    return 0.85;
            case Dynamics::Loud:      return 1.08;
            case Dynamics::Accented:  return 0.92;
            case Dynamics::Crescendo: return 0.55 + 0.50 * (beat / loopLen);
            case Dynamics::Breathing: return (bar % 2 == 0) ? 0.98 : 0.72;
        }
        return 1.0;
    }

    int pieceOf (int note)
    {
        switch (note)
        {
            case gm::Kick: return 0;
            case gm::Snare: case gm::SideStick: case gm::HandClap: return 1;
            case gm::ClosedHat: case gm::OpenHat: case gm::PedalHat: return 2;
            default: return 3;
        }
    }

    // Mesma peça batendo muito perto dela mesma (ghost da aleatoriedade em cima da nota principal, nota
    // duplicada, flam): fica só a principal, a mais forte.
    //  - menos de 0,09 tempo (nota duplicada, ghost colada ou flam, também nas viradas): a mais fraca sai.
    //  - de 0,09 a 0,2 tempo (bumbo, caixa, aro e tons, fora das viradas): a mais fraca cai para 35% da principal.
    //  - hi-hat: só a regra das notas coladas (o swing aproxima as semicolcheias de propósito).
    void cleanCloseHits (std::vector<NoteEvent>& out, const std::vector<std::pair<double, double>>& fills)
    {
        auto inFill = [&] (double beat)
        {
            for (auto& f : fills)
                if (beat >= f.first - 0.15 && beat < f.second + 0.01) return true;
            return false;
        };
        std::vector<bool> drop (out.size(), false);
        for (size_t i = 0; i < out.size(); ++i)
        {
            for (size_t j = i + 1; j < out.size() && ! drop[i] && out[j].beat - out[i].beat < 0.2; ++j)
            {
                if (drop[j] || out[j].note != out[i].note) continue;
                const double gap = out[j].beat - out[i].beat;
                const int piece = pieceOf (out[i].note);
                const bool fill = inFill (out[i].beat) || inFill (out[j].beat);
                const size_t main = out[j].velocity > out[i].velocity ? j : i;
                const size_t weak = main == i ? j : i;
                if (gap < 0.09)
                {
                    drop[weak] = true;   // colada, duplicada ou flam: fica só a nota no tempo certo
                }
                else if (piece != 2 && ! fill)
                {
                    out[weak].velocity = std::min (out[weak].velocity, std::max (1, (int) std::lround (out[main].velocity * 0.35)));
                }
            }
        }
        size_t k = 0;
        for (size_t i = 0; i < out.size(); ++i)
            if (! drop[i]) out[k++] = out[i];
        out.resize (k);
    }
} // namespace

namespace
{
    // estilo DANCEHALL 2K: os riddims dos anos 2000 aprovados pelo Mastor (28 e 29/11/2026). Uma linha de 16 passos
    // por peça, na contagem com a caixa no 2 e no 4; é uma interpretação do clima de cada riddim, não transcrição.
    // O hi-hat da tabela só toca com o baterista DANCEHALL 2K; os outros bateristas usam o hi-hat e o balanço deles.
    struct DhVariant { const char* name; const char *kick, *snare, *clap, *rim, *conga, *hat, *open; bool openLast; };
    const DhVariant kDhVariants[numDancehallVariants] =
    {
        { "DIWALI",           "x...x...x...x...", "....x.......x...", "...x..x....x..x.", "",                 "..x....x..x....x", "xxxxxxxxxxxxxxxx", "", true },
        { "BOUNCE",           "....x..x....x...", "....x.......x...", "...x..x....x..x.", "..x.......x.....", "",                 "..x...x...x...x.", "", false },
        { "DIGITAL PONTUADO", "x..x..x.x..x..x.", "....x.......x...", "...x..x....x..x.", "",                 "",                 "x.xxx.xxx.xxx.xx", "", true },
        { "DEMBOW 2K",        "x...x...x...x...", "...xx.x....xx.x.", "....x.......x...", "",                 "",                 "xxxxxxxxxxxxxxxx", "", true },
        { "APPLAUSE",         "x...x...x...x...", "....x.......x...", "....x..x....x..x", "",                 "",                 "x.x.x.x.x.x.x.x.", "", false },
        { "BUZZ",             "....x.......x..x", "....x.......x...", "",                 "..x...x...x...x.", "",                 "xxxxxxxxxxxxxxxx", "", false },
        { "COOLIE DANCE",     "x..x..x.x..x..x.", "....x.......x...", "...x..x....x..x.", "",                 "..x.x..x..x.x..x", "x.x.x.x.x.x.x.x.", "", false },
        { "MAD ANTZ",         "x.....x.x.....x.", "....x.......x...", "",                 "",                 "",                 "xx.xxx.xxx.xxx.x", "..x...x...x...x.", false },
        { "FIESTA",           "x.......x.x.....", "....x.......x...", "",                 "..x.......x.....", "",                 "x.x.x.x.x.x.x.x.", "", false },
    };

    bool on (const char* line, int st) { return line[0] != 0 && line[st] == 'x'; }

    uint8_t eighthsOf (const char* line)
    {
        uint8_t m = 0;
        for (int e = 0; e < 8; ++e) if (on (line, e * 2)) m = (uint8_t) (m | (1 << e));
        return m;
    }

    const DhVariant& riddimOf (const Settings& s) { return kDhVariants[std::clamp (s.dhVariant, 0, numDancehallVariants - 1)]; }

    // bumbo, caixa, palma, aro e conga do riddim (o hi-hat fica em buildDancehallHats)
    void buildDancehallStyle (Builder& b, Rng& rng)
    {
        const auto& s = b.s;
        const auto& v = riddimOf (s);
        for (int bar = 0; bar < s.bars; ++bar)
        {
            const bool lastBar = bar == s.bars - 1;
            for (int st = 0; st < kStepsPerBar; ++st)
            {
                const double t = stepPos (bar, st);
                // bumbo e caixa: as colcheias vêm da BATIDA PRINCIPAL (o riddim já traz a dele, e dá para editar);
                // as semicolcheias, da tabela do riddim
                const bool kick  = (st % 2 == 0) ? maskHas (s.kickMask, st / 2)  : on (v.kick, st);
                const bool snare = (st % 2 == 0) ? maskHas (s.snareMask, st / 2) : on (v.snare, st);
                if (kick)  b.add (t, gm::Kick, st % 4 == 0 ? 108 : 100);
                if (snare) addBackbeat (b, t, s.backbeat, (st == 4 || st == 12) ? 112 : 100);
                if (on (v.clap, st))  b.add (t, gm::HandClap, (st == 4 || st == 12 || st == 3 || st == 11) ? 106 : 96, 0.0625);
                if (on (v.rim, st))   b.add (t, gm::SideStick, 84, 0.0625);
                if (on (v.conga, st)) b.add (t, gm::TomHigh, st % 4 == 2 ? 82 : 72, 0.0625);
            }
            if (s.strict) continue;
            // ghost da palma no "a" do 4, chamando o compasso seguinte
            if (v.clap[0] && ! lastBar && rng.chance (s.randSnare * 0.35))
                b.add (stepPos (bar, 15), gm::HandClap, (int) rng.range (52, 70), 0.0625);
        }
    }

    // hi-hat da tabela (só o baterista DANCEHALL 2K): acento no "&", aberto no "&" do 4 do último compasso
    void buildDancehallHats (Builder& b)
    {
        const auto& s = b.s;
        const auto& v = riddimOf (s);
        for (int bar = 0; bar < s.bars; ++bar)
        {
            const bool lastBar = bar == s.bars - 1;
            for (int st = 0; st < kStepsPerBar; ++st)
            {
                const double t = stepPos (bar, st);
                if (on (v.open, st) || (v.openLast && lastBar && st == 14)) { b.add (t, gm::OpenHat, v.openLast ? 98 : 92, 0.2); continue; }
                if (v.openLast && lastBar && st == 15) continue;   // deixa o aberto soar
                if (on (v.hat, st)) b.add (t, gm::ClosedHat, st % 4 == 2 ? 100 : (st % 4 == 0 ? 72 : 52), 0.0625);
            }
        }
    }
} // namespace

const char* dancehallVariantName (int v) { return kDhVariants[std::clamp (v, 0, numDancehallVariants - 1)].name; }
uint8_t dancehallKickMask  (int v)       { return eighthsOf (kDhVariants[std::clamp (v, 0, numDancehallVariants - 1)].kick); }
uint8_t dancehallSnareMask (int v)       { return eighthsOf (kDhVariants[std::clamp (v, 0, numDancehallVariants - 1)].snare); }

Pattern generate (const Settings& in)
{
    Settings s = in;
    s.bars = std::clamp (s.bars, 1, 4);
    if (s.drummer == Drummer::Digikal) { s.machine = true; s.swing = Swing::Straight; }   // tempo de máquina
    if (s.drummer == Drummer::Dancehall2K) s.swing = Swing::Straight;                      // programado no grid

    Builder b { s, {} };

    Rng kickRng  (s.seed * 7919u + 1u);
    Rng snareRng (s.seed * 7919u + 2u);
    Rng hatRng   (s.seed * 7919u + 3u);
    Rng percRng  (s.seed * 7919u + 4u);
    Rng humanRng (s.seed * 7919u + 5u);
    Rng introRng (s.seed * 7919u + 6u);

    if (s.style == Style::Dancehall2K)
    {
        // estilo DANCEHALL 2K: o riddim dá bumbo, caixa, palma, aro e conga; o hi-hat é o do baterista
        // (o DANCEHALL 2K usa o da tabela)
        buildDancehallStyle (b, snareRng);
        if (s.drummer == Drummer::Dancehall2K) buildDancehallHats (b);
        else                                   buildHats (b, hatRng);
    }
    else
    {
        buildKick  (b, kickRng);
        buildSnare (b, snareRng);
        buildHats  (b, hatRng);
    }
    buildPerc  (b, percRng);

    Pattern p;
    p.lengthInBeats = s.bars * 4.0;

    Feel feel = feelOf (s.drummer);
    if (s.machine) { feel.swingDelta = 0.0; for (auto& l : feel.late) l = 0.0; }   // a máquina não "senta" atrás do tempo
    const float rand[4] = { s.randKick, s.randSnare, s.randHat, s.randPerc };
    // microtempo humano em semínimas, no máximo (com a aleatoriedade da peça em 100%). Calibrado pela medição de
    // bateria de reggae tocada por percussionistas em bateria acústica com MIDI (Wright & Berdahl, Stanford CS229, 2005:
    // desvio médio |MT| de 0,0188 tempo e desvio padrão de 0,0248): ±A uniforme dá média A/2, então hi-hat 0,036 ≈ 0,018.
    // O bumbo varia menos (é a âncora), a caixa um pouco menos que o prato. O atraso fixo de cada baterista (late) soma a isso.
    const double timingAmount[4] = { 0.024, 0.030, 0.036, 0.030 };

    auto finish = [&] (const std::vector<NoteEvent>& raw, double len, int barOverride, std::vector<NoteEvent>& out,
                       const std::vector<std::pair<double, double>>& fills)
    {
        for (auto e : raw)
        {
            const int piece = pieceOf (e.note);
            const bool isHat = (piece == 2);
            if (barOverride != 0) e.bar = barOverride;

            // swing (o baterista sempre deixa sua marca no balanço)
            if (isHat || s.swingAll)
                e.beat = applySwing (e.beat, s.swing, feel.swingDelta);

            // dinâmica
            double vel = e.velocity;
            if (s.dynamics == Dynamics::Accented)
            {
                const double frac = e.beat - std::floor (e.beat);
                const bool downbeat = frac < 0.02;
                vel = downbeat ? vel * 1.15 : 64.0 + (vel - 64.0) * 0.6 - 10.0;
            }
            vel *= dynamicsScale (s, e.beat, len);

            // humanização: velocidade e microtempo proporcionais à aleatoriedade da peça
            const double r = rand[piece];
            if (s.machine)
            {
                // drum machine: grade exata e acento de dois níveis
                vel = vel >= 92.0 ? 118.0 : (vel >= 50.0 ? 88.0 : 60.0);
            }
            else
            {
                vel += humanRng.range (-18.0, 18.0) * r;
                if (e.beat > 0.0) // não tira o "1" do lugar, para o loop não começar atrasado
                    e.beat += humanRng.range (-1.0, 1.0) * timingAmount[piece] * r + feel.late[piece];
            }

            e.velocity = std::clamp ((int) std::lround (vel), 1, 127);
            e.beat = std::clamp (e.beat, 0.0, len - 0.001);
            out.push_back (e);
        }
        std::stable_sort (out.begin(), out.end(),
                          [] (const NoteEvent& x, const NoteEvent& y) { return x.beat < y.beat; });
        cleanCloseHits (out, fills);
    };

    finish (b.ev, p.lengthInBeats, 0, p.events, b.fills);

    if (s.intro)
    {
        Settings introSettings = s;
        introSettings.bars = 1;
        Builder ib { introSettings, {} };
        buildIntro (ib, introRng);
        p.introLengthInBeats = 4.0;
        finish (ib.ev, p.introLengthInBeats, -1, p.intro, ib.fills);
    }
    return p;
}

const char* styleName (Style s)
{
    switch (s)
    {
        case Style::Rockers: return "Rockers";
        case Style::OneDrop: return "One Drop";
        case Style::BoomBap: return "Boom Bap";
        case Style::Dembow:  return "Dembow";
        case Style::Dancehall2K: return "Dancehall 2K";
    }
    return "";
}

uint8_t defaultKickMask (Style s)
{
    switch (s)
    {
        case Style::Rockers: return 0x11;   // 1 e 3 (Style Scott / Roots Radics)
        case Style::OneDrop: return 0x44;   // 2 e 4 (junto com a caixa)
        case Style::BoomBap: return 0x29;   // 1, "e" do 2, "e" do 3
        case Style::Dembow:  return 0x55;   // 1, 2, 3 e 4 (quatro no chão)
        case Style::Dancehall2K: return 0x55;   // DIWALI (o riddim escolhido troca: dancehallKickMask)
    }
    return 0x11;
}

uint8_t defaultKickMask (Style s, Drummer d)
{
    if (d != Drummer::Dancehall2K) return defaultKickMask (s);
    switch (s)
    {
        case Style::Rockers: return 0x55;   // DIWALI: bumbo nos 4 tempos
        case Style::OneDrop: return 0x44;   // BOUNCE: junto com a caixa no 2 e no 4 (+ o "a" do 2)
        case Style::BoomBap: return 0x99;   // DIGITAL PONTUADO: 1, "&" do 2, 3, "&" do 4 (+ o "a" do 1 e do 3)
        case Style::Dembow:  return 0x55;
        case Style::Dancehall2K: return 0x55;
    }
    return 0x55;
}

uint8_t defaultSnareMask (Style s) { return s == Style::Dembow ? 0 : 0x44; }   // 2 e 4 (o dembow tem a figura própria)

const char* drummerName (Drummer d)
{
    switch (d)
    {
        case Drummer::StyleScott:     return "Style Scott";
        case Drummer::SantaDavis:     return "Santa Davis";
        case Drummer::CarltonBarrett: return "Carlton Barrett";
        case Drummer::SlyDunbar:      return "Sly Dunbar";
        case Drummer::Digikal:        return "Digikal";
        case Drummer::Dancehall2K:    return "Dancehall 2K";
    }
    return "";
}

bool isMT40 (const Settings& s) { return (s.seed % 2u) == 1u; }

const char* digikalMachineName (const Settings& s) { return isMT40 (s) ? "Casio MT-40" : "Oberheim DMX"; }

const char* swingName (Swing s)
{
    switch (s)
    {
        case Swing::Straight: return "Reto";
        case Swing::Light:    return "Leve 54%";
        case Swing::Medium:   return "Medio 58%";
        case Swing::Heavy:    return "Pesado 62%";
        case Swing::Shuffle:  return "Shuffle (tercina)";
    }
    return "";
}

} // namespace dubdrums

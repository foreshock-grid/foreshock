#include "status.hpp"

#include <algorithm>

#include "text.hpp"

namespace api {
namespace {

std::int64_t wrap_sub(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) - static_cast<std::uint64_t>(b));
}

bool contains(std::string_view text, std::string_view part) {
    return text.find(part) != std::string_view::npos;
}

bool ends_with(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

bool starts_with_pt(std::string_view s) {
    return to_ascii_lower(trim_unicode(s)).starts_with("pt");
}

std::string escape(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '&':
                out += "&amp;";
                break;
            case '<':
                out += "&lt;";
                break;
            case '>':
                out += "&gt;";
                break;
            case '"':
                out += "&quot;";
                break;
            case '\'':
                out += "&#39;";
                break;
            default:
                out.push_back(c);
        }
    }
    return out;
}

std::string whole(float v) { return fixed(static_cast<double>(v), 0); }

std::string tenth(float v) { return fixed(static_cast<double>(v), 1); }

std::string unit_text(Lang lang, std::int64_t s) {
    std::int64_t n = s;
    const char* unit = "s";
    if (s >= 172'800) {
        n = s / 86'400;
        unit = lang == Lang::Pt ? "dias" : "days";
    } else if (s >= 3600) {
        n = s / 3600;
        unit = "h";
    } else if (s >= 60) {
        n = s / 60;
        unit = "min";
    }
    return std::to_string(n) + " " + unit;
}

std::vector<std::string> power_lines(Lang lang, std::int64_t now_us, const Card& c) {
    bool pt = lang == Lang::Pt;
    std::vector<std::string> out;
    if (c.vrms && (c.state == State::Normal || c.state == State::Alert)) {
        float v = *c.vrms;
        bool inside = v >= V_LOW && v <= V_HIGH;
        std::string limits = whole(V_LOW) + "–" + whole(V_HIGH) + " V";
        if (pt && inside) {
            out.push_back("Tensão agora " + whole(v) + " V.");
        } else if (!pt && inside) {
            out.push_back("Voltage now " + whole(v) + " V.");
        } else if (pt) {
            out.push_back("Tensão agora " + whole(v) + " V, fora dos limites (" + limits + ").");
        } else {
            out.push_back("Voltage now " + whole(v) + " V, outside the limits (" + limits + ").");
        }
    }
    if (c.source->kind != "sensor" && c.power.empty()) return out;
    const Power* cut = nullptr;
    for (const Power& p : c.power) {
        if (p.kind == "interruption") {
            cut = &p;
            break;
        }
    }
    if (cut != nullptr) {
        std::string when = ago(lang, now_us, cut->starts_us);
        std::string long_ = span(lang, wrap_sub(cut->ends_us, cut->starts_us));
        const std::optional<std::string>& cause = cut->cause;
        if (cause == "power" && pt) {
            out.push_back("Último corte de energia " + when + ", durante " + long_ +
                          " (o sensor reiniciou).");
        } else if (cause == "power") {
            out.push_back("Last power cut " + when + ", for " + long_ + " (the sensor restarted).");
        } else if (cause == "connection" && pt) {
            out.push_back("Última falha de dados " + when + ", durante " + long_ +
                          " (o sensor ficou ligado; perdeu-se a ligação).");
        } else if (cause == "connection") {
            out.push_back("Last data gap " + when + ", for " + long_ +
                          " (the sensor stayed on; the connection was lost).");
        } else if (pt) {
            out.push_back("Última interrupção " + when + ", durante " + long_ +
                          " (corte de energia ou da ligação).");
        } else {
            out.push_back("Last interruption " + when + ", for " + long_ +
                          " (power or connection cut).");
        }
    } else if (pt) {
        out.push_back("Sem interrupções nos últimos " + std::to_string(ALERT_DAYS) + " dias.");
    } else {
        out.push_back("No interruption in the last " + std::to_string(ALERT_DAYS) + " days.");
    }
    for (const Power& p : c.power) {
        if (p.kind != "voltage") continue;
        std::string v = p.value ? whole(*p.value) + " V, " : std::string();
        std::string when = ago(lang, now_us, p.starts_us);
        std::string long_ = span(lang, wrap_sub(p.ends_us, p.starts_us));
        if (pt) {
            out.push_back(
                cat({"Última tensão fora dos limites ", when, " (", v, "durante ", long_, ")."}));
        } else {
            out.push_back(
                cat({"Last voltage outside the limits ", when, " (", v, "for ", long_, ")."}));
        }
        break;
    }
    return out;
}

constexpr const char* STYLE =
    "body{margin:0;font:16px/1.4 system-ui,sans-serif;background:#0d1117;color:#e6edf3}"
    "main{max-width:640px;margin:0 auto;padding:16px}"
    "h1{font-size:22px;margin:0 0 12px}"
    ".banner{border-radius:12px;padding:16px;font-size:20px;font-weight:600;margin-bottom:16px}"
    ".card{background:#161b22;border-radius:12px;padding:14px 16px;margin-bottom:10px;border-left:"
    "6px solid #8b949e}"
    ".top{display:flex;justify-content:space-between;align-items:baseline;gap:8px}"
    ".name{font-weight:600}.score{font-size:28px;font-weight:700}"
    ".why{margin-top:6px}.foot,.tag,details{color:#8b949e;font-size:14px}details{margin-top:6px}"
    ".tag{border:1px solid #8b949e;border-radius:6px;padding:0 6px;margin-left:6px}"
    ".Normal{border-color:#3fb950}.Alert{border-color:#f85149}"
    ".banner.Normal{background:#12361f}.banner.Alert{background:#4a1714}.banner.Silent,.banner."
    "Waiting{background:#161b22}"
    ".notice{font-size:15px;font-weight:400;margin-top:6px;color:#f0c674}"
    "a{color:#58a6ff}"
    "input,button{font:inherit;padding:10px;border-radius:8px;border:1px solid #30363d;margin-top:"
    "8px;width:100%;box-sizing:border-box}"
    "input{background:#0d1117;color:#e6edf3}button{background:#238636;color:#fff;border:0}";

}

std::optional<Lang> parse_lang(std::string_view s) {
    if (s == "en") return Lang::En;
    if (s == "pt") return Lang::Pt;
    return std::nullopt;
}

std::optional<Profile> parse_profile(std::string_view s) {
    if (s == "home") return Profile::Home;
    if (s == "business") return Profile::Business;
    return std::nullopt;
}

Lang pick_lang(std::optional<std::string_view> query,
               std::optional<std::string_view> accept_language) {
    if (query && starts_with_pt(*query)) return Lang::Pt;
    if (query && to_ascii_lower(trim_unicode(*query)) == "en") return Lang::En;
    if (accept_language) {
        std::string_view first = accept_language->substr(0, accept_language->find(','));
        if (starts_with_pt(first)) return Lang::Pt;
    }
    return Lang::En;
}

std::vector<const Latest*> considered(std::span<const Latest> latest, std::string_view source) {
    std::vector<const Latest*> own;
    for (const Latest& l : latest) {
        if (l.source == source) own.push_back(&l);
    }
    std::vector<const Latest*> confirmed;
    for (const Latest* l : own) {
        if (ends_with(l->score.model, "-confirmed")) confirmed.push_back(l);
    }
    return confirmed.empty() ? own : confirmed;
}

const Latest* top(std::span<const Latest> latest, std::string_view source) {
    const Latest* best = nullptr;
    for (const Latest* l : considered(latest, source)) {
        if (best == nullptr || !(best->score.score >= l->score.score)) best = l;
    }
    return best;
}

std::vector<Card> cards(std::span<const Source> sources, std::span<const Latest> latest,
                        std::int64_t now_us) {
    std::vector<Card> out;
    for (const Source& source : sources) {
        if (source.kind != "sensor" && source.kind != "simulation") continue;
        Card c;
        c.source = &source;
        c.top = top(latest, source.id);
        bool silent = source.kind == "sensor" &&
                      (!source.last_seen_us || wrap_sub(now_us, *source.last_seen_us) > STALE_US);
        if (silent) {
            c.state = State::Silent;
        } else if (c.top == nullptr) {
            c.state = State::Waiting;
        } else if (c.top->score.score >= ALERT_AT) {
            c.state = State::Alert;
        } else {
            c.state = State::Normal;
        }
        out.push_back(std::move(c));
    }
    std::stable_sort(out.begin(), out.end(), [](const Card& a, const Card& b) {
        auto rank = [](State s) { return s == State::Alert ? 0 : (s == State::Silent ? 1 : 2); };
        return rank(a.state) < rank(b.state);
    });
    return out;
}

std::string span(Lang lang, std::int64_t us) {
    return unit_text(lang, std::max<std::int64_t>(us, 0) / 1'000'000);
}

std::string ago(Lang lang, std::int64_t now_us, std::int64_t t_us) {
    std::int64_t s = std::max<std::int64_t>(wrap_sub(now_us, t_us), 0) / 1'000'000;
    if (s < 10) return lang == Lang::En ? "just now" : "agora mesmo";
    std::string text = unit_text(lang, s);
    return lang == Lang::En ? text + " ago" : "há " + text;
}

const char* plain(Lang lang, const Latest& t) {
    const std::string& r = t.score.reason;
    std::string_view m = t.score.model;
    while (ends_with(m, "-confirmed")) m.remove_suffix(10);
    const char* voltage = lang == Lang::En ? "Voltage far from 230 V." : "Tensão longe dos 230 V.";
    const char* damping = lang == Lang::En
                              ? "Slow grid oscillation that is dying out too slowly."
                              : "Oscilação lenta da rede que se atenua demasiado devagar.";
    const char* band = lang == Lang::En ? "Slow grid oscillation stronger than usual."
                                        : "Oscilação lenta da rede mais forte do que o habitual.";
    const char* other =
        lang == Lang::En ? "Score above the alert level." : "Pontuação acima do nível de alerta.";
    if (m == "voltage" || contains(r, "raised mostly by voltage")) return voltage;
    if (m == "prony" || contains(r, "raised mostly by mode damping")) return damping;
    if (m == "band-power" || contains(r, "raised mostly by band power")) return band;
    return other;
}

std::string render(std::span<const Card> cards, std::int64_t now_us, Lang lang, Profile profile) {
    bool pt = lang == Lang::Pt;
    bool business = profile == Profile::Business;
    std::size_t alerts = 0;
    std::size_t simulated = 0;
    std::size_t silent = 0;
    for (const Card& c : cards) {
        if (c.state == State::Alert) {
            ++alerts;
            if (c.source->kind == "simulation") ++simulated;
        }
        if (c.state == State::Silent) ++silent;
    }
    const char* sim_word = pt ? "simulação" : "simulation";
    std::string klass;
    std::string headline;
    if (cards.empty()) {
        klass = "Waiting";
        headline = pt ? "Ainda sem sensores" : "No sensors yet";
    } else if (alerts > 0) {
        std::string sim = simulated == alerts ? std::string(" (") + sim_word + ")" : std::string();
        std::string n = std::to_string(cards.size());
        klass = "Alert";
        headline = pt ? "Instabilidade detetada em " + std::to_string(alerts) + " de " + n +
                            " sensor(es)" + sim
                      : "Instability detected on " + std::to_string(alerts) + " of " + n +
                            " sensor(s)" + sim;
    } else if (silent == cards.size()) {
        klass = "Silent";
        headline = pt ? "Nenhum sensor está a enviar dados" : "No sensor is sending data";
    } else {
        klass = "Normal";
        headline = pt ? "Rede normal" : "Grid normal";
    }
    std::string notice;
    if (silent > 0 && silent < cards.size()) {
        std::string names;
        for (const Card& c : cards) {
            if (c.state != State::Silent) continue;
            if (!names.empty()) names += ", ";
            names += c.source->name ? *c.source->name : c.source->id;
        }
        std::string text =
            pt ? "Sem dados de " + std::to_string(silent) + " sensor(es): " + names + "."
               : "No data from " + std::to_string(silent) + " sensor(s): " + names + ".";
        notice = "<div class=\"notice\">" + escape(text) + "</div>";
    }
    std::string refresh = std::to_string(REFRESH_S);
    std::string h;
    h.reserve(4096);
    h += "<!doctype html><html lang=\"" + std::string(pt ? "pt-PT" : "en") +
         "\"><head><meta charset=\"utf-8\">"
         "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
         "<meta http-equiv=\"refresh\" content=\"" +
         refresh + "\"><title>Foreshock: " + escape(headline) + "</title><style>" + STYLE +
         "</style></head><body><main><h1>Foreshock</h1><div class=\"banner " + klass + "\">" +
         escape(headline) + notice + "</div>";
    for (const Card& c : cards) {
        const char* state = "Waiting";
        const char* label = pt ? "a arrancar" : "starting";
        switch (c.state) {
            case State::Normal:
                state = "Normal";
                label = "normal";
                break;
            case State::Alert:
                state = "Alert";
                label = pt ? "instabilidade" : "instability";
                break;
            case State::Silent:
                state = "Silent";
                label = pt ? "sem dados" : "no data";
                break;
            case State::Waiting:
                break;
        }
        bool live = c.state == State::Normal || c.state == State::Alert;
        std::string updated;
        if (live && c.top != nullptr) {
            updated = std::string(", ") + (pt ? "atualizado" : "updated") + " " +
                      ago(lang, now_us, c.top->score.t_us);
        }
        std::string score;
        if (live && c.top != nullptr && business) score = whole(c.top->score.score);
        std::string why;
        if (c.state == State::Silent) {
            if (c.source->last_seen_us) {
                std::string when = ago(lang, now_us, *c.source->last_seen_us);
                why = pt ? "Última comunicação " + when + ": corte de energia ou da ligação?"
                         : "Last heard from " + when + ": power or connection cut?";
            } else {
                why = pt ? "Nunca comunicou." : "Never heard from.";
            }
        } else if (c.state == State::Alert && c.top != nullptr) {
            why = plain(lang, *c.top);
        } else if (c.state == State::Normal) {
            why = pt ? "Sem sinais de instabilidade." : "No sign of instability.";
        } else {
            why = pt ? "A recolher os primeiros 10 minutos de dados."
                     : "Collecting the first 10 minutes of data.";
        }
        std::string last;
        if (c.state == State::Waiting) {
            last.clear();
        } else if (c.last_alert) {
            std::string when = ago(lang, now_us, c.last_alert->first);
            std::string points = whole(c.last_alert->second);
            if (pt && !business) {
                last = cat({"Último alerta ", when, "."});
            } else if (!business) {
                last = cat({"Last alert ", when, "."});
            } else if (pt) {
                last = cat({"Último alerta ", when, " (pontuação ", points, ")."});
            } else {
                last = cat({"Last alert ", when, " (score ", points, ")."});
            }
        } else if (pt) {
            last = cat({"Sem alertas nos últimos ", std::to_string(ALERT_DAYS), " dias."});
        } else {
            last = cat({"No alert in the last ", std::to_string(ALERT_DAYS), " days."});
        }
        std::string power;
        for (const std::string& line : power_lines(lang, now_us, c)) {
            power += "<div class=\"foot\">" + escape(line) + "</div>";
        }
        std::string tag;
        if (c.source->kind == "simulation") {
            tag = std::string("<span class=\"tag\">") + sim_word + "</span>";
        }
        std::string detail;
        if (c.top != nullptr && business) {
            detail = std::string("<details><summary>") +
                     (pt ? "Detalhe técnico" : "Technical detail") + "</summary>" +
                     escape(c.source->id) + ", " + escape(c.top->score.model) + " " +
                     tenth(c.top->score.score) + ": " + escape(c.top->score.reason) + "</details>";
        }
        std::string ack;
        if (c.state == State::Alert && c.ack && business) {
            std::string text =
                pt ? "Confirmado por " + c.ack->first + " " + ago(lang, now_us, c.ack->second) + "."
                   : "Acknowledged by " + c.ack->first + " " + ago(lang, now_us, c.ack->second) +
                         ".";
            ack = "<div class=\"foot\">" + escape(text) + "</div>";
        } else if (c.state == State::Alert && !c.ack && business) {
            ack = "<div class=\"foot\"><a href=\"/status/ack?source=" + escape(c.source->id) +
                  "&amp;lang=" + (pt ? "pt" : "en") + "\">" +
                  (pt ? "Confirmar que já vi" : "Acknowledge") + "</a></div>";
        }
        h += cat({"<div class=\"card ",
                  state,
                  "\"><div class=\"top\"><span><span class=\"name\">",
                  escape(c.source->name ? *c.source->name : c.source->id),
                  "</span>",
                  tag,
                  "<br><span class=\"foot\">",
                  label,
                  updated,
                  "</span></span><span class=\"score\">",
                  score,
                  "</span></div><div class=\"why\">",
                  escape(why),
                  "</div><div class=\"foot\">",
                  escape(last),
                  "</div>",
                  ack,
                  power,
                  detail,
                  "</div>"});
    }
    if (!business) {
        h += "<p class=\"foot\">" +
             (pt ? "Atualiza a cada " + refresh + " s." : "Refreshes every " + refresh + " s.") +
             "</p></main></body></html>";
    } else if (pt) {
        h += "<p class=\"foot\">Pontuação de 0 a 100 por sensor; " + whole(ALERT_AT) +
             " ou mais é um alerta. Atualiza a cada " + refresh +
             " s. <a href=\"/\">Painel detalhado</a></p></main></body></html>";
    } else {
        h += "<p class=\"foot\">Score 0–100 per sensor; " + whole(ALERT_AT) +
             " or more is an alert. Refreshes every " + refresh +
             " s. <a href=\"/\">Detailed dashboard</a></p></main></body></html>";
    }
    return h;
}

std::string ack_page(const Source& source, Lang lang) {
    bool pt = lang == Lang::Pt;
    std::string shown = escape(source.name ? *source.name : source.id);
    const char* code = pt ? "pt" : "en";
    return std::string("<!doctype html><html lang=\"") + (pt ? "pt-PT" : "en") +
           "\"><head><meta charset=\"utf-8\">"
           "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
           "<title>Foreshock</title><style>" +
           STYLE +
           "</style></head><body><main><h1>Foreshock</h1>"
           "<form class=\"card Alert\" method=\"post\" action=\"/status/ack\">"
           "<div class=\"name\">" +
           shown + "</div><div class=\"why\">" +
           (pt ? "Registe quem viu este alerta. O nome fica no cartão até ao próximo alerta."
               : "Record who has seen this alert. The name stays on the card until the next "
                 "alert.") +
           "</div><input type=\"hidden\" name=\"source\" value=\"" + escape(source.id) +
           "\"><input type=\"hidden\" name=\"lang\" value=\"" + code +
           "\"><input name=\"name\" maxlength=\"40\" required autocomplete=\"name\" "
           "placeholder=\"" +
           (pt ? "O seu nome" : "Your name") + "\"><button>" + (pt ? "Confirmar" : "Acknowledge") +
           "</button></form><p class=\"foot\"><a href=\"/status?lang=" + code + "\">" +
           (pt ? "Voltar" : "Back") + "</a></p></main></body></html>";
}

}

# Hard questions

Answers must be ready before the semi-final. Each answer: two or three sentences, only claims that are in [SOURCES.md](../research/SOURCES.md) or in our own measured results. Owner in brackets.

| # | Question | Draft answer | Owner |
|---|----------|--------------|-------|
| 1 | Isn't this what REN already does? | REN monitors the transmission grid with PMUs and is implementing the ENTSO-E recommendations; we do not compete with that. We give distribution operators and critical sites, who had no real-time view on 28 April, an alert they can act on. | Risk |
| 2 | How many false alarms? | (Our measured false alarms per month on KIT and NESO normal data.) | Risk |
| 3 | How much warning do you give in practice? | (Minutes before 11:33 the score crossed the threshold in the 28 April reconstruction; state whether real or simulated data.) | Risk |
| 4 | Who pays, and how much? | Subscription per critical site and per grid zone for distribution operators. (Prices and sources.) | Risk |
| 5 | How are you different from Whisker Labs? | | All |
| 6 | How do you know it works outside 28 April? | (24 Jul 2021 separation result; false-alarm rate on years of normal data.) | Risk |
| 7 | Why does a sensor in a house measure anything useful about the transmission grid? | Frequency is common to the whole synchronous area, so a socket sees the same oscillation modes as a substation; per-cycle sampling makes the 0.63 Hz mode visible, which 1 s public data cannot show. | CTO |
| 8 | What happens if the system fails? | | CTO |
| 9 | Did the oscillations cause the blackout? | No. The ENTSO-E final report attributes it to interlinked factors centred on voltage and reactive-power control; the poorly damped oscillations shaped the system state beforehand. That is exactly the kind of warning sign we monitor: instability building up, not a single cause. | Risk |

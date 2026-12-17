\version "2.26.0"
% Time signatures and tempo that change: 4/4 at quarter = 60, 3/4 at 120, 5/4 "Allegro",
% 2/2 at half = 60; ledger lines far above and below the staves.
\header { title = "Meters and Tempi" tagline = ##f }
\paper { #(set-paper-size "a4") }
upper = \fixed c' {
  \clef treble \key bes \major \time 4/4 \tempo 4 = 60
  bes4 c' d' ees' | f'1 |
  \time 3/4 \tempo 4 = 120 bes'4 c'' d'' | f''2. |
  \time 5/4 \tempo "Allegro" d'4 c' bes a g | f2. r2 |
  \time 2/2 \tempo 2 = 60 bes2 f'2 | <d' f' bes'>1 \bar "|."
}
lower = \fixed c {
  \clef bass \key bes \major \time 4/4
  bes,1 | f,1 |
  \time 3/4 bes,2. | f,,2. |
  \time 5/4 g,2 f,2 ees,4 | d,2. r2 |
  \time 2/2 ees,2 f,2 | bes,,1 \bar "|."
}
\score { \new PianoStaff << \new Staff \upper \new Staff \lower >> \layout { } \midi { } }

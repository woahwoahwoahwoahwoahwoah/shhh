\version "2.26.0"
% Rhythm: sixteenths, thirty-seconds, a dotted eighth and sixteenth, a double-dotted quarter,
% eighth-note triplets, rests of several values, ties inside a measure, and 6/8 time.
\header { title = "Rhythms" tagline = ##f }
\paper { #(set-paper-size "a4") }
upper = \fixed c' {
  \clef treble \key c \major \time 4/4 \tempo 4 = 80
  c16 d e f g8 a b4 r4 | c'8. b16 a8.. g32 f4 r8 e8 |
  \tuplet 3/2 { c8 d e } \tuplet 3/2 { f g a } b2 | g32 a b c' d' c' b a g8 r8 e4~ e8 d |
  \time 6/8 e8 f g a4 g8 | f4. r4. | e8 d c d4 e8 | c2. \bar "|."
}
lower = \fixed c {
  \clef bass \key c \major \time 4/4
  c2 g,2 | f,4 r4 c2 |
  a,2 g,2 | e,4 f,4 g,4 c4 |
  \time 6/8 c4. g,4. | f,4. g,4. | a,4. g,4. | c2. \bar "|."
}
\score { \new PianoStaff << \new Staff \upper \new Staff \lower >> \layout { } \midi { } }

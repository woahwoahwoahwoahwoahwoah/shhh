\version "2.26.0"
% Hands taking turns in 2/4: the right hand rests while the left plays, and back; eighths and
% quarters, then both together.
\header { title = "Separate Hands" tagline = ##f }
\paper { #(set-paper-size "a4") }
upper = \fixed c' {
  \clef treble \key d \major \time 2/4 \tempo 4 = 112
  d8 e fis g | r2 | a8 g fis e | r2 |
  d'4 cis' | b4 a | r2 | <d fis a>2 \bar "|."
}
lower = \fixed c {
  \clef bass \key d \major \time 2/4
  r2 | d8 e fis g | r2 | a8 g fis e |
  r2 | r2 | g,8 a, b, cis | d2 \bar "|."
}
\score { \new PianoStaff << \new Staff \upper \new Staff \lower >> \layout { } \midi { } }

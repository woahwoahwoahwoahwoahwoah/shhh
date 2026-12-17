\version "2.26.0"
% Two pages: a repeated section with first and second endings, then more music after a page
% break. The MIDI unfolds the repeat (played twice, endings taken in turn).
\header { title = "Repeats Across Pages" tagline = ##f }
\paper { #(set-paper-size "a4") }
upper = \fixed c' {
  \clef treble \key c \major \time 4/4 \tempo 4 = 108
  \repeat volta 2 {
    c4 e g e | f4 a c' a | g4 b d' b |
    \alternative { { c'2 g2 } { c'1 } }
  }
  e4 f g a | g2 e2 | f4 e d c | b,1 |
  \pageBreak
  c4 c g g | a4 a g2 | f4 f e e | d4 d c2 |
  e4 g c' g | f4 a c' a | g4 f e d | c1 \bar "|."
}
lower = \fixed c {
  \clef bass \key c \major \time 4/4
  \repeat volta 2 {
    c2 g,2 | f,2 a,2 | g,2 b,2 |
    \alternative { { c2 e2 } { c1 } }
  }
  c1 | c1 | f,2 g,2 | g,1 |
  \pageBreak
  c2 e2 | f2 e2 | d2 c2 | g,2 c2 |
  c2 e2 | f2 f2 | g2 g,2 | c1 \bar "|."
}
music = \new PianoStaff << \new Staff \upper \new Staff \lower >>
\score { \music \layout { } }
\score { \unfoldRepeats \music \midi { } }

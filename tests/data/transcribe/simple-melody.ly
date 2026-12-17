\version "2.26.0"
% A single-staff melody in C major, 3/4: one note at a time, quarters, halves, a dotted half.
\header { title = "Simple Melody" tagline = ##f }
\paper { #(set-paper-size "a4") }
melody = \fixed c' {
  \clef treble \key c \major \time 3/4 \tempo 4 = 100
  c4 d e | f2 e4 | d4 e c | g2. |
  a4 g f | e2 d4 | c4 d b, | c2. \bar "|."
}
\score { \new Staff \melody \layout { } \midi { } }

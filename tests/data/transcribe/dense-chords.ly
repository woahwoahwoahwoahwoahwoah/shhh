\version "2.26.0"
% Dense piano chords in F minor (four flats), 4/4: three- and four-note chords in both hands,
% accidentals inside chords, half and whole chords.
\header { title = "Dense Chords" tagline = ##f }
\paper { #(set-paper-size "a4") }
upper = \fixed c' {
  \clef treble \key f \minor \time 4/4 \tempo 4 = 72
  <f aes c'>2 <e g c'>2 | <f aes des'>4 <f aes c'>4 <e g bes c'>2 |
  <c' f' aes'>4 <bes des' g'>4 <aes c' f'>2 | <g b d' f'>2 <e g c' e'>2 |
  <f aes c' f'>1 \bar "|."
}
lower = \fixed c {
  \clef bass \key f \minor \time 4/4
  <f, c f>2 <c, c>2 | <des, des>4 <f, f>4 <c, g, c>2 |
  <f, c>4 <ees, bes,>4 <aes, ees>2 | <g, d>2 <c, g, e>2 |
  <f, c f>1 \bar "|."
}
\score { \new PianoStaff << \new Staff \upper \new Staff \lower >> \layout { } \midi { } }

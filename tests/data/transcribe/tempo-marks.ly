\version "2.26.0"
% Test score for shhh's Transcribe: tempo marks counting other notes than the quarter — a dotted
% quarter in 6/8, an eighth in 3/8, a half in cut time — and a tempo word with a number
% ("Andante ♩ = 76"). The MIDI LilyPond writes alongside is the ground truth.
\header { title = "Tempo Marks" tagline = ##f }
\paper { #(set-paper-size "a4") }

upper = \fixed c' {
  \clef treble \key c \major \time 6/8 \tempo 4. = 60
  c'4. e'4. | g'4. e'4. |
  \time 3/8 \tempo 8 = 144 c''8 b' a' | g'4. |
  \time 2/2 \tempo 2 = 54 f'2 e'2 | d'1 |
  \time 4/4 \tempo "Andante" 4 = 76 c'4 e' g' c'' | c''1 \bar "|."
}

lower = \fixed c {
  \clef bass \key c \major \time 6/8
  c4. g,4. | c4. c,4. |
  \time 3/8 a,4. | g,4. |
  \time 2/2 f,2 g,2 | g,1 |
  \time 4/4 c1 | c,1 \bar "|."
}

\score {
  \new PianoStaff <<
    \new Staff = "up" \upper
    \new Staff = "down" \lower
  >>
  \layout { }
  \midi { }
}

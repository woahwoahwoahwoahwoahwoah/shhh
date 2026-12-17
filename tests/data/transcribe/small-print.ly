\version "2.26.0"
% Test score for shhh's Transcribe: grand-staff-basics.ly in small print (staff size 13, staff
% lines about 1.15 mm apart), to check that small print is read at a finer resolution.
% The original's notes follow:
% A grand staff in G major, 4/4, quarter = 96.
% Covers single notes, beamed eighths, a dotted quarter, chords in both hands, a tie
% across a bar line, rests, ledger lines above the staff and accidentals that differ
% from the key signature. The MIDI LilyPond writes alongside is the ground truth.
\header { title = "Small Print" tagline = ##f }
#(set-global-staff-size 13)
\paper { #(set-paper-size "a4") }

upper = \fixed c' {
  \clef treble \key g \major \time 4/4 \tempo 4 = 96
  g4 a b c' | d'8 c' b a g4 r | <b d'>2 <c' e'>4. fis8 | g1~ |
  g2 r4 d'' | f'4 fis' c'' cis'' | b'2. r4 | <g b d'>1 \bar "|."
}

lower = \fixed c {
  \clef bass \key g \major \time 4/4
  g,2 d | g,4 b, d g | c2 d | g,4 d g d |
  e2 a, | d1 | g,2 d,4 r | <g, d>1 \bar "|."
}

\score {
  \new PianoStaff <<
    \new Staff = "up" \upper
    \new Staff = "down" \lower
  >>
  \layout { }
  \midi { }
}

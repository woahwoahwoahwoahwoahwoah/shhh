import { escape, icon, mark } from '../html.mjs'
import { render } from '../markdown.mjs'
import { site } from '../site.mjs'

const notes = render(site.notes.replace(/^# .*\n/, ''))
const lists = notes.html.split(/(?=<h2 )/).filter(part => part.trim())
const lead = lists[0].startsWith('<h2') ? null : /<p>(.*?)<\/p>/s.exec(lists.shift())

const earlier = [
  ['0.9.2', 'December 29, 2026', 'Smart Humanization, YouTube links in both readers and complete backups. Withdrawn, all of it is in 0.9.3', false],
  ['0.8.3', 'December 28, 2026', 'Three looks for the Piano Visualizer, and a Listening floater that hears more'],
  ['0.8.0', 'December 27, 2026', 'Updates that install themselves, a Listening floater and MuseScore scores'],
  ['0.7.2', 'December 23, 2026', 'A switch for velocity, and floaters that open smoothly'],
  ['0.7.0', 'December 22, 2026', 'The compact window, sustain modes and velocity curves'],
  ['0.6.5', 'December 20, 2026', 'The Sheet Library as a floater over the game'],
  ['0.6.0', 'December 19, 2026', 'More than 30,000 sheets, and MIDI devices'],
  ['0.5.0', 'December 17, 2026', 'The first release on GitHub']
]

export const page = {
  path: 'download/',
  kind: 'download',
  title: 'Download',
  description: `Download shhh ${site.version} for Windows 10 and 11. Free, open source, no installer. With release notes, checksum and system requirements.`,
  body: `<div class="page grid take">
<div class="told"><h1>Download shhh</h1>
<p class="lead">For Windows 10 and 11, 64-bit. A zip file without an installer: unpack it and start <code>shhh.exe</code>.</p>
<div class="actions"><a class="button main" href="${site.latest}" data-asset>${icon('download')}<span>Download version <span data-version>${site.version}</span></span></a><a class="button" href="${site.repo}">${mark}GitHub</a></div>
<p class="note">The file comes from the project's releases on GitHub. There is a <a href="${site.mirror}">mirror on SourceForge</a> as well.</p></div>
<dl class="facts" data-facts>
<div><dt>Latest version</dt><dd data-version>${site.version}</dd></div>
<div data-if="date" hidden><dt>Released</dt><dd></dd></div>
<div data-if="size" hidden><dt>Size</dt><dd></dd></div>
<div><dt>File</dt><dd class="mono" data-file>${site.file}</dd></div>
<div data-if="sum" hidden><dt>SHA-256</dt><dd class="mono sum"></dd></div>
<div><dt>License</dt><dd><a href="${site.repo}/blob/main/LICENSE">GPL-3.0</a></dd></div>
</dl></div>

<section class="page grid piece-of"><h2>Installation</h2><div class="prose"><ol class="steps">
<li><h3>Unpack</h3><p>Put the folder somewhere of your own, such as Documents.</p></li>
<li><h3>Start</h3><p>Open <code>shhh.exe</code>. If Windows says it protected your PC, choose More info and Run anyway. The program isn't signed with a paid certificate.</p></li>
<li><h3>First start</h3><p>The first start reads the community's sheet boards, which takes a few minutes. After that, shhh opens at once and works offline.</p></li>
<li><h3>Play</h3><p>Search the Sheet Library, press Play, then Start, and click into your game.</p></li></ol>
<p>shhh tells you when there is a new version, and you download it here. Unpack it into a new folder and use that one. Your sheets and settings are kept, because they live outside the program's folder.</p>
<p><a class="arrow" href="~/docs/installation/">Requirements and details ${icon('next')}</a></p></div></section>

<section class="page grid piece-of notes" id="notes"><h2>What's new in ${site.version}</h2><div class="prose">
${lead ? `<p class="lead">${lead[1]}</p>` : ''}
${lists.map(list => list.replace(/<a class="here"[^>]*>(.*?)<\/a>/, '$1').replaceAll('h2', 'h3')).join('')}</div></section>

<section class="page grid piece-of"><h2>Earlier versions</h2><div class="prose"><ul class="older">${earlier.map(([v, day, text, there = true]) => `<li>${there ? `<a href="${site.releases}/tag/v${v}">${v}</a>` : `<b>${v}</b>`}<span>${escape(text)}</span><time>${day}</time></li>`).join('')}</ul>
<p><a class="arrow" href="${site.releases}">All releases on GitHub ${icon('next')}</a></p></div></section>`
}

import { escape, icon, mark } from './html.mjs'
import { site } from './site.mjs'

const links = [['features/', 'Features'], ['technology/', 'Technology'], ['docs/', 'Docs'], ['download/', 'Download']]

const columns = [
  ['Product', [['~/features/', 'Features'], ['~/download/', 'Download'], ['~/download/#notes', 'Release notes'], ['~/docs/updates/', 'Updates']]],
  ['Docs', [['~/docs/getting-started/', 'Getting started'], ['~/docs/playback/', 'Playback'], ['~/docs/transcription/', 'Transcription'], ['~/docs/troubleshooting/', 'Troubleshooting'], ['~/docs/faq/', 'Questions']]],
  ['Technology', [['~/technology/', 'How it plays'], ['~/technology/transcription/', 'How it hears'], ['~/technology/problems/', 'Problems and answers']]],
  ['Project', [[site.repo, 'GitHub'], [site.issues, 'Report a problem'], [site.releases, 'All releases'], [`${site.repo}/blob/main/LICENSE`, 'License, GPL-3.0']]]
]

export async function layout(page, tags) {
  const title = page.path === '' ? page.title : `${page.title} · shhh`
  const here = page.path.split('/')[0]
  const menu = links.map(([to, text]) => `<a href="~/${to}"${here === to.slice(0, -1) ? ' aria-current="page"' : ''}>${text}</a>`).join('')
  const foot = columns.map(([name, items]) => `<nav aria-label="${name}"><h2>${name}</h2>${items.map(([to, text]) => `<a href="${to}">${text}</a>`).join('')}</nav>`).join('')
  return `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${escape(title)}</title>
<meta name="description" content="${escape(page.description)}">
<meta name="theme-color" content="#000000">
<meta name="color-scheme" content="dark">
<link rel="canonical" href="${site.address}${page.path === '404.html' ? '' : page.path}">
<meta property="og:type" content="website">
<meta property="og:title" content="${escape(title)}">
<meta property="og:description" content="${escape(page.description)}">
<meta property="og:image" content="${site.address}assets/social.png">
<meta property="og:url" content="${site.address}${page.path === '404.html' ? '' : page.path}">
<meta name="twitter:card" content="summary_large_image">
<link rel="icon" href="~/assets/icon.png">
<link rel="preload" href="~/assets/fonts/schibsted-grotesk-latin.woff2" as="font" type="font/woff2" crossorigin>
<link rel="stylesheet" href="~/assets/site.css?${tags.css}">
<script src="~/assets/site.js?${tags.js}" defer></script>
</head>
<body class="${page.kind}">
<a class="skip" href="#main">Skip to the content</a>
<header class="top">
<div class="page">
<a class="brand" href="~/" aria-label="shhh, home"><img src="~/assets/logo.webp" width="36" height="36" alt=""><span>shhh</span></a>
<button class="menu" type="button" aria-expanded="false" aria-controls="menu">Menu</button>
<nav id="menu" aria-label="Main">${menu}<a class="source" href="${site.repo}">${mark}GitHub</a></nav>
</div>
</header>
<main id="main">
${page.body}
</main>
<footer class="foot">
<div class="page">
<div class="sign"><img src="~/assets/logo.webp" width="64" height="64" alt="" loading="lazy"><p>shhh ${site.version}. Free and open source.<br>Not associated with Roblox or any other game.</p></div>
${foot}
</div>
</footer>
</body>
</html>
`
}

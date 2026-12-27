if (document.querySelector('[data-asset]')) {
  const show = release => {
    const asset = release?.assets?.find(a => /^shhh-[\d.]+-windows-x64\.zip$/.test(a.name) && a.state === 'uploaded')
    if (!asset || !asset.browser_download_url.startsWith('https://github.com/woahwoahwoahwoahwoahwoah/shhh/releases/download/')) return
    for (const link of document.querySelectorAll('[data-asset]')) link.href = asset.browser_download_url
    for (const place of document.querySelectorAll('[data-version]')) place.textContent = release.tag_name.replace(/^v/, '')
    const facts = document.querySelector('[data-facts]')
    if (!facts) return
    const set = (name, text) => {
      const row = facts.querySelector(`[data-if="${name}"]`)
      if (!row || !text) return
      row.querySelector('dd').textContent = text
      row.hidden = false
    }
    facts.querySelector('[data-file]').textContent = asset.name
    set('date', new Date(release.published_at).toLocaleDateString('en-US', { year: 'numeric', month: 'long', day: 'numeric' }))
    set('size', `${Math.round(asset.size / 1e6)} MB`)
    set('sum', asset.digest?.replace('sha256:', ''))
  }
  const kept = (() => {
    try {
      const saved = JSON.parse(sessionStorage.getItem('release'))
      return saved && Date.now() - saved.at < 1800000 ? saved.release : null
    } catch { return null }
  })()
  if (kept) show(kept)
  else fetch('https://api.github.com/repos/woahwoahwoahwoahwoahwoah/shhh/releases/latest', { headers: { accept: 'application/vnd.github+json' } })
    .then(answer => answer.ok ? answer.json() : null)
    .then(release => {
      if (!release) return
      show(release)
      try { sessionStorage.setItem('release', JSON.stringify({ at: Date.now(), release: { tag_name: release.tag_name, published_at: release.published_at, assets: release.assets } })) } catch {}
    })
    .catch(() => {})
}

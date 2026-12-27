const follow = (links, line) => {
  const pairs = [...links].map(link => [link, document.getElementById(link.hash.slice(1))]).filter(([, target]) => target)
  if (!pairs.length) return
  let waiting = false
  const mark = () => {
    waiting = false
    let now = pairs[0][0]
    for (const [link, target] of pairs) if (target.getBoundingClientRect().top < line) now = link
    if (innerHeight + scrollY > document.documentElement.scrollHeight - 4) now = pairs.at(-1)[0]
    for (const [link] of pairs) link.classList.toggle('on', link === now)
  }
  addEventListener('scroll', () => {
    if (!waiting) requestAnimationFrame(mark)
    waiting = true
  }, { passive: true })
  mark()
}
follow(document.querySelectorAll('.toc a'), 140)
follow(document.querySelectorAll('.index a'), 200)

const side = document.querySelector('.side'), here = side?.querySelector('.tree [aria-current]')
if (here) {
  const box = side.getBoundingClientRect(), row = here.getBoundingClientRect()
  if (row.bottom > box.bottom - 40) side.scrollTop += row.top - box.top - box.height / 2
}

const find = document.querySelector('[data-find]')
if (find) {
  const hits = document.querySelector('.hits'), tree = document.querySelector('.tree'), base = find.dataset.find.replace('find.json', '')
  let words
  const load = async () => { words ??= fetch(find.dataset.find).then(answer => answer.json()).catch(() => []) }
  const show = async () => {
    const query = find.value.trim().toLowerCase().split(/\s+/).filter(Boolean)
    if (!query.length) {
      hits.hidden = true
      tree.hidden = false
      return
    }
    await load()
    const found = (await words).map(([page, part, to, text]) => {
      const title = page.toLowerCase(), head = part.toLowerCase(), body = text.toLowerCase()
      let score = 0
      for (const word of query) {
        const here = (title.includes(word) ? 4 : 0) + (head.includes(word) ? 6 : 0) + (body.includes(word) ? 1 + Math.min(3, body.split(word).length - 2) * 0.4 : 0)
        if (!here) return null
        score += here
      }
      return { page, part, to, score }
    }).filter(Boolean).sort((a, b) => b.score - a.score).slice(0, 12)
    hits.replaceChildren(...(found.length ? found.map(({ page, part, to }) => {
      const item = document.createElement('li'), link = document.createElement('a'), name = document.createElement('strong'), where = document.createElement('small')
      link.href = base + to
      name.textContent = part || page
      where.textContent = part ? page : ''
      link.append(name, where)
      item.append(link)
      return item
    }) : [Object.assign(document.createElement('li'), { className: 'none', textContent: 'Nothing found. Try a single word.' })]))
    hits.hidden = false
    tree.hidden = true
  }
  find.addEventListener('focus', load, { once: true })
  find.addEventListener('input', show)
  find.addEventListener('keydown', e => {
    if (e.key === 'Enter') hits.querySelector('a')?.click()
    if (e.key === 'Escape') {
      find.value = ''
      show()
    }
  })
  document.addEventListener('keydown', e => {
    if (e.key !== '/' || e.ctrlKey || e.metaKey || e.target.closest('input, textarea')) return
    e.preventDefault()
    find.focus()
  })
}

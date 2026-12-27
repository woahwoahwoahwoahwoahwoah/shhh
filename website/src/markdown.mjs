import { caps, escape, sheet } from './html.mjs'

const keyName = /^(?:(?:Ctrl|Alt|Shift|Win)\+)*(?:Ctrl|Alt|Shift|Esc|Enter|Tab|Space|Backspace|Del|Up|Down|Left|Right|F\d{1,2}|[A-Z0-9,=\-[\]\\'])$/

export const slug = text => text.toLowerCase().replace(/<[^>]*>/g, '').replace(/[^\p{L}\p{N}\s_-]/gu, '').trim().replace(/\s/g, '-')

export function inline(text, options = {}) {
  const kept = []
  const keep = html => `\u0000${kept.push(html) - 1}\u0000`
  let out = text.replace(/`([^`]+)`/g, (_, code) => {
    const plain = code.replaceAll('\\|', '|')
    if (options.keys !== false && keyName.test(plain)) return keep(caps(plain))
    if (options.notation && /[[\]{}]|^[\w!@$%^*( ]+$/.test(plain)) return keep(`<code>${sheet(plain)}</code>`)
    return keep(`<code>${escape(plain)}</code>`)
  })
  out = escape(out.replaceAll('\\|', '|'))
    .replace(/\[([^\]]+)\]\(([^)\s]+)\)/g, (_, label, to) => `<a href="${options.link ? options.link(to) : to}">${label}</a>`)
    .replace(/\*\*([^*]+)\*\*/g, '<strong>$1</strong>')
    .replace(/\*([^*\n]+)\*/g, '<em>$1</em>')
  return out.replace(/\u0000(\d+)\u0000/g, (_, i) => kept[i])
}

const cells = line => line.trim().replace(/^\||\|$/g, '').split(/(?<!\\)\|/).map(cell => cell.trim())

export function render(source, options = {}) {
  const lines = source.replaceAll('\r', '').split('\n'), out = [], headings = []
  const say = text => inline(text, options)
  let title = '', i = 0
  while (i < lines.length) {
    const line = lines[i]
    if (!line.trim()) { i++; continue }
    const head = /^(#{1,4})\s+(.*)$/.exec(line)
    if (head) {
      const level = head[1].length, text = head[2]
      if (level === 1) title = text
      else {
        const id = slug(text)
        headings.push({ level, text, id })
        out.push(`<h${level} id="${id}"><a class="here" href="#${id}">${say(text)}</a></h${level}>`)
      }
      i++
      continue
    }
    if (line.startsWith('```')) {
      const kind = line.slice(3).trim(), body = []
      for (i++; !lines[i].startsWith('```'); i++) body.push(lines[i])
      i++
      const text = body.join('\n')
      out.push(`<pre${kind ? ` class="${kind}"` : ''}><code>${kind === 'text' && options.notation ? sheet(text) : escape(text)}</code></pre>`)
      continue
    }
    const picture = /^!\[([^\]]+)\]\(\.\.\/screenshots\/([\w-]+)\.webp\)$/.exec(line.trim())
    if (picture) {
      out.push(options.picture(picture[2], picture[1]))
      i++
      continue
    }
    if (line.startsWith('|')) {
      const rows = []
      for (; i < lines.length && lines[i].startsWith('|'); i++) rows.push(cells(lines[i]))
      const [top, , ...body] = rows, titled = top.some(Boolean)
      out.push(`<div class="table"><table>${titled ? `<thead><tr>${top.map(c => `<th scope="col">${say(c)}</th>`).join('')}</tr></thead>` : ''}<tbody>${body.map(r => `<tr>${r.map((c, n) => n === 0 && r[0] ? `<th scope="row">${say(c)}</th>` : `<td>${say(c)}</td>`).join('')}</tr>`).join('')}</tbody></table></div>`)
      continue
    }
    const item = /^(-|\d+\.)\s+/
    if (item.test(line)) {
      const tag = line.startsWith('-') ? 'ul' : 'ol', items = []
      for (; i < lines.length && (item.test(lines[i]) || /^\s{2,}\S/.test(lines[i])); i++) {
        if (item.test(lines[i])) items.push(lines[i].replace(item, ''))
        else items[items.length - 1] += ` ${lines[i].trim()}`
      }
      out.push(`<${tag}>${items.map(text => `<li>${say(text)}</li>`).join('')}</${tag}>`)
      continue
    }
    const body = []
    for (; i < lines.length && lines[i].trim() && !/^(#{1,4}\s|```|\||-\s|\d+\.\s)/.test(lines[i]); i++) body.push(lines[i].trim())
    out.push(`<p>${say(body.join(' '))}</p>`)
  }
  return { title, html: out.join('\n'), headings }
}

const layout = '1!2@34$5%6^78*9(0qQwWeErtTyYuiIoOpPasSdDfgGhHjJklLzZxcCvVbBnm'
const steps = [0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6]
const isBlack = n => [1, 3, 6, 8, 10].includes(n % 12)
const columnOf = n => 7 * Math.floor(n / 12) + steps[n % 12]
const calm = matchMedia('(prefers-reduced-motion: reduce)')

class Piano {
  constructor() {
    this.tones = new Map()
    this.muted = false
  }
  wake() {
    if (this.context) {
      if (this.context.state === 'suspended') this.context.resume()
      return
    }
    const Context = window.AudioContext || window.webkitAudioContext
    if (!Context) return
    this.context = new Context({ latencyHint: 'interactive' })
    const limit = this.context.createDynamicsCompressor()
    this.out = this.context.createGain()
    this.out.gain.value = 0.5
    this.out.connect(limit).connect(this.context.destination)
  }
  tone(n) {
    if (this.tones.has(n)) return this.tones.get(n)
    const rate = this.context.sampleRate, midi = n + 36, base = 440 * 2 ** ((midi - 69) / 12)
    const size = Math.round(rate * (3.4 - n * 0.032)), data = new Float32Array(size)
    const stiff = 0.00007 * 2 ** (Math.abs(midi - 45) / 9) + 0.00005
    for (let h = 1; h <= 14; h++) {
      const hz = base * h * Math.sqrt(1 + stiff * h * h)
      if (hz > 7200) break
      const level = h ** -1.15 * Math.exp(-hz / 4200) * (h % 8 === 0 ? 0.25 : 1)
      const fall = (0.9 + n * 0.05) * (1 + 0.28 * (h - 1))
      for (const [share, speed, tune] of [[0.78, 2.1, 1.0004], [0.22, 0.55, 0.9996]]) {
        const turn = 2 * Math.cos(2 * Math.PI * hz * tune / rate), fade = Math.exp(-fall * speed / rate)
        let y1 = 0, y2 = -Math.sin(2 * Math.PI * hz * tune / rate), gain = level * share
        for (let i = 0; i < size; i++) {
          const y = turn * y1 - y2
          y2 = y1
          y1 = y
          data[i] += y1 * gain
          gain *= fade
        }
      }
    }
    const soft = Math.round(rate * 0.0035), last = Math.round(rate * 0.12)
    let peak = 0
    for (let i = 0; i < size; i++) {
      if (i < soft) data[i] *= i / soft
      if (i > size - last) data[i] *= (size - i) / last
      peak = Math.max(peak, Math.abs(data[i]))
    }
    const buffer = this.context.createBuffer(1, size, rate)
    buffer.copyToChannel(data.map(v => v / peak), 0)
    this.tones.set(n, buffer)
    return buffer
  }
  strike(n, ms, force = 1, late = 0) {
    if (this.muted || !this.context) return
    const at = this.context.currentTime + late / 1000, source = this.context.createBufferSource(), gain = this.context.createGain()
    source.buffer = this.tone(n)
    gain.gain.setValueAtTime(force * (0.62 - n * 0.0035), at)
    gain.gain.setTargetAtTime(0, at + Math.max(0.12, ms / 1000), 0.11)
    source.connect(gain).connect(this.out)
    source.start(at)
    source.stop(at + ms / 1000 + 1)
  }
}

class Player {
  constructor(root) {
    this.root = root
    this.events = waltz.map(([text, at, long], i) => {
      const keys = [...text].filter(c => layout.includes(c)), chord = keys.length > 1
      return { i, text, at, chord, keys: keys.map((c, k) => ({ c, n: layout.indexOf(c), long: Array.isArray(long) ? long[k] : long })) }
    })
    const last = this.events.at(-1)
    this.end = last.at + last.keys[0].long
    this.piano = new Piano()
    this.index = 0
    this.pos = this.events[0].at
    this.aim = this.pos
    this.mode = 'manual'
    this.running = false
    this.shift = 0
    this.pressed = new Set()
    this.wrong = false
    this.canvas = root.querySelector('.roll')
    this.board = root.querySelector('.board')
    this.pitch = root.querySelector('.pitch')
    this.strip = root.querySelector('.strip')
    this.say = root.querySelector('.say')
    this.act = root.querySelector('.act')
    this.keys = [...this.board.children]
    this.buildStrip()
    this.listen()
    this.resize()
    this.show()
    if (!calm.matches) this.arrive()
  }
  buildStrip() {
    this.strip.replaceChildren(...this.events.map(e => {
      const chip = document.createElement('span')
      chip.className = e.chord ? 'chip chord' : 'chip'
      chip.textContent = e.text
      return chip
    }))
  }
  listen() {
    new ResizeObserver(() => this.resize()).observe(this.canvas)
    document.fonts?.ready.then(() => this.resize())
    new IntersectionObserver(([seen]) => {
      this.visible = seen.intersectionRatio > 0.35
      if (!this.visible) {
        this.engaged = false
        if (this.running) this.stop()
      }
    }, { threshold: [0, 0.35, 0.6] }).observe(this.root)
    document.addEventListener('visibilitychange', () => { if (document.hidden && this.running) this.stop() })
    document.addEventListener('pointerdown', e => { this.engaged = this.root.contains(e.target) })
    for (const input of this.root.querySelectorAll('input[name="mode"]')) input.addEventListener('change', () => this.setMode(input.value))
    this.act.addEventListener('click', () => this.press())
    const sound = this.root.querySelector('.mute')
    sound.addEventListener('click', () => {
      this.piano.muted = !this.piano.muted
      sound.setAttribute('aria-pressed', String(this.piano.muted))
    })
    this.board.addEventListener('pointerdown', e => {
      const key = e.target.closest('i')
      if (!key) return
      this.piano.wake()
      this.typed(layout[this.keys.indexOf(key)])
    })
    document.addEventListener('keydown', e => this.key(e))
  }
  key(e) {
    if (!this.visible || e.repeat || e.ctrlKey || e.altKey || e.metaKey || e.target.closest?.('input:not([type="radio"]), textarea, select, [contenteditable]')) return
    if (e.key === '=' || (e.key === '-' && this.engaged)) {
      this.press(true)
      e.preventDefault()
    } else if (e.key === '\\' && this.mode === 'automatic') this.press()
    else if (e.key === "'") {
      this.go(0)
      e.preventDefault()
    } else if (e.key === ']' && this.index > 0) this.go(this.index - 1)
    else if (this.engaged && layout.includes(e.key)) {
      this.piano.wake()
      this.typed(e.key)
      e.preventDefault()
    }
  }
  setMode(mode) {
    this.stop()
    this.mode = mode
    this.engaged = true
    this.clearTry()
    this.show()
  }
  press(trigger) {
    this.piano.wake()
    this.warm()
    if (this.mode === 'manual') this.next()
    else if (this.mode === 'natural') this.advance()
    else if (this.running) this.stop()
    else if (!trigger || !this.running) this.start()
  }
  warm() {
    if (this.warmed || !this.piano.context) return
    this.warmed = true
    const wanted = [...new Set(this.events.flatMap(e => e.keys.map(k => k.n)))]
    const idle = window.requestIdleCallback || (work => setTimeout(work, 30))
    const more = () => {
      const n = wanted.find(n => !this.piano.tones.has(n))
      if (n === undefined) return
      this.piano.tone(n)
      idle(more)
    }
    idle(more)
  }
  light(n, ms, kind = 'on') {
    const key = this.keys[n]
    clearTimeout(key.timer)
    key.classList.remove('on', 'off')
    key.classList.add(kind)
    key.timer = setTimeout(() => key.classList.remove(kind), Math.max(120, ms - 30))
  }
  play(e) {
    e.keys.forEach((k, i) => {
      this.piano.strike(k.n, k.long, e.chord ? 0.78 : 1, i * 4)
      this.light(k.n, k.long)
    })
  }
  next() {
    const e = this.events[this.index]
    this.play(e)
    this.advance()
  }
  advance() {
    this.clearTry()
    if (this.index + 1 >= this.events.length) this.index = 0
    else this.index++
    this.glide(this.events[this.index].at)
    this.show()
  }
  go(index) {
    this.clearTry()
    this.index = index
    if (this.running) this.origin = performance.now() - this.events[index].at
    else this.glide(this.events[index].at)
    this.show()
  }
  glide(to) {
    if (calm.matches || to < this.pos) {
      this.pos = this.aim = to
      this.draw()
      return
    }
    this.aim = to
    this.tick()
  }
  start() {
    this.running = true
    this.pos = this.aim = this.events[this.index].at
    this.origin = performance.now() - this.pos + 350
    this.show()
    this.tick()
  }
  stop() {
    if (!this.running) return
    this.running = false
    this.glide(this.events[this.index].at)
    this.show()
  }
  clearTry() {
    this.pressed.clear()
    this.wrong = false
  }
  typed(c) {
    const n = layout.indexOf(c), e = this.events[this.index]
    if (this.mode !== 'natural') {
      this.piano.strike(n, 500)
      this.light(n, 300)
      return
    }
    const right = e.keys.find(k => k.c === c)
    this.piano.strike(n, right ? right.long : 260)
    this.light(n, right ? right.long : 260, right ? 'on' : 'off')
    if (right) this.pressed.add(c)
    else this.wrong = true
    if (e.keys.every(k => this.pressed.has(k.c))) this.advance()
    else this.show()
  }
  arrive() {
    this.shift = 1
    const begin = performance.now()
    const step = now => {
      const t = Math.min(1, (now - begin) / 1100)
      this.shift = (1 - t) ** 4
      this.draw()
      if (t < 1) requestAnimationFrame(step)
    }
    requestAnimationFrame(step)
  }
  tick() {
    if (this.ticking) return
    this.ticking = true
    let before = performance.now()
    const step = now => {
      const past = Math.min(64, now - before)
      before = now
      if (this.running) {
        this.pos = now - this.origin
        while (this.running && this.events[this.index].at <= this.pos) {
          this.play(this.events[this.index])
          if (++this.index >= this.events.length) {
            this.index = 0
            this.running = false
            this.pos = this.aim = this.events[0].at
          }
          this.show()
        }
      } else {
        const far = this.aim - this.pos
        this.pos = far < 1 ? this.aim : this.pos + far * (1 - Math.exp(-past / 42))
      }
      this.draw()
      if (this.running || this.pos !== this.aim) requestAnimationFrame(step)
      else this.ticking = false
    }
    requestAnimationFrame(step)
  }
  show() {
    const chips = this.strip.children, e = this.events[this.index]
    for (let i = 0; i < chips.length; i++) chips[i].classList.toggle('past', i < this.index)
    this.strip.querySelector('.now')?.classList.remove('now', 'bad')
    chips[this.index].classList.add('now')
    chips[this.index].classList.toggle('bad', this.wrong)
    const chip = chips[this.index]
    this.strip.style.transform = `translateX(${-Math.max(0, chip.offsetLeft - 44)}px)`
    this.root.dataset.mode = this.mode
    this.root.classList.toggle('running', this.running)
    const name = this.act.querySelector('span')
    if (this.mode === 'manual') {
      this.say.textContent = 'Press = for each note.'
      name.textContent = 'Next note'
    } else if (this.mode === 'automatic') {
      this.say.textContent = this.running ? 'Plays by itself, in the time of the score. = stops it.' : 'Press Start.'
      name.textContent = this.running ? 'Stop' : 'Start'
    } else {
      const left = e.keys.filter(k => !this.pressed.has(k.c)).map(k => k.c).join(' ')
      this.say.textContent = this.wrong ? `Not quite. The sheet has ${left}.` : `Type it yourself. Next: ${left}`
      name.textContent = 'Skip'
    }
  }
  resize() {
    const box = this.canvas.getBoundingClientRect(), dense = Math.min(2, devicePixelRatio || 1)
    if (!box.width) return
    this.w = box.width
    this.h = box.height
    this.canvas.width = Math.round(box.width * dense)
    this.canvas.height = Math.round(box.height * dense)
    this.ink = this.canvas.getContext('2d')
    this.ink.setTransform(dense, 0, 0, dense, 0, 0)
    const hole = this.pitch.getBoundingClientRect()
    const edge = hole.right - box.left, foot = hole.bottom - box.top
    this.words = edge < box.width - 40 ? edge : 0
    this.dim = Object.fromEntries(['#2f9a5f', '#3fb774', '#c9c9c9', '#f4f4f4'].map(color => {
      const fade = this.ink.createLinearGradient(0, foot, 0, foot + 80)
      fade.addColorStop(0, `${color}30`)
      fade.addColorStop(1, color)
      return [color, fade]
    }))
    this.draw()
    this.show()
  }
  draw() {
    const { ink, w, h } = this
    if (!ink) return
    const unit = w / 36, scale = Math.max(0.11, h / 3400)
    ink.clearRect(0, 0, w, h)
    ink.fillStyle = '#080808'
    ink.fillRect(0, 0, w, h)
    ink.fillStyle = '#030303'
    for (let n = 0; n < 61; n++) if (isBlack(n)) ink.fillRect((columnOf(n) - 0.32) * unit, 0, unit * 0.64, h)
    ink.fillStyle = '#212121'
    for (let c = 7; c < 36; c += 7) ink.fillRect(Math.round(c * unit), 0, 1, h)
    const away = this.shift * h * 0.9
    for (const e of this.events) {
      const foot = h - (e.at - this.pos) * scale - away
      if (foot < -240) break
      for (const k of e.keys) {
        const tall = Math.max(8, k.long * scale - 3), top = foot - tall
        if (top > h || foot < 0) continue
        const black = isBlack(k.n), x = black ? (columnOf(k.n) - 0.31) * unit : (columnOf(k.n) + 0.07) * unit, wide = unit * (black ? 0.62 : 0.86)
        const color = e.chord ? (black ? '#2f9a5f' : '#3fb774') : black ? '#c9c9c9' : '#f4f4f4'
        ink.fillStyle = x < this.words ? this.dim[color] : color
        ink.beginPath()
        ink.roundRect(x, top, wide, tall, Math.min(4, wide / 3))
        ink.fill()
      }
    }
  }
}

const player = document.getElementById('player')
if (player) new Player(player)

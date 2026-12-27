const menu = document.querySelector('.menu')
if (menu) {
  const nav = document.getElementById('menu')
  const set = open => {
    nav.classList.toggle('open', open)
    menu.setAttribute('aria-expanded', String(open))
  }
  menu.addEventListener('click', () => set(!nav.classList.contains('open')))
  document.addEventListener('keydown', e => {
    if (e.key === 'Escape' && nav.classList.contains('open')) {
      set(false)
      menu.focus()
    }
  })
  document.addEventListener('pointerdown', e => { if (!e.target.closest('.top')) set(false) })
}

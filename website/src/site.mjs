import { readFileSync } from 'node:fs'

const read = file => readFileSync(new URL(`../../${file}`, import.meta.url), 'utf8')
const version = /project\(shhh VERSION ([\d.]+)/.exec(read('CMakeLists.txt'))[1]
const repo = 'https://github.com/woahwoahwoahwoahwoahwoah/shhh'

export const site = {
  version,
  repo,
  base: '/shhh/',
  address: 'https://woahwoahwoahwoahwoahwoah.github.io/shhh/',
  latest: `${repo}/releases/latest`,
  releases: `${repo}/releases`,
  issues: `${repo}/issues`,
  file: `shhh-${version}-windows-x64.zip`,
  mirror: 'https://sourceforge.net/projects/shhh/files/latest/download',
  notes: read('update.md')
}

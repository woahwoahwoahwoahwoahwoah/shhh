import { icon } from '../html.mjs'

export const page = {
  path: '404.html',
  kind: 'missing',
  title: 'Page not found',
  description: 'This page of the shhh website doesn\'t exist.',
  body: `<div class="page grid lost"><h1>There is no key here</h1><p class="lead">The page you asked for doesn't exist or has moved. The documentation was rearranged with version 0.8.0.</p><p class="ways-on"><a class="arrow" href="~/">Start page ${icon('next')}</a><a class="arrow" href="~/docs/">Documentation ${icon('next')}</a><a class="arrow" href="~/download/">Download ${icon('next')}</a></p></div>`
}

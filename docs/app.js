'use strict';

// Keep the site usable from both the repository path and the domain root.
const nav = document.querySelector('#nav');
const menu = document.querySelector('.menu');
const links = [...nav.querySelectorAll('a')];
const sections = links.map(link => document.querySelector(link.hash));

function setMenu(open) {
  nav.classList.toggle('open', open);
  menu.setAttribute('aria-expanded', String(open));
  menu.querySelector('use').setAttribute('href', open ? '#cross' : '#menu');
}

menu.addEventListener('click', event => {
  const open = !nav.classList.contains('open');
  setMenu(open);
  if (open && !event.detail) links[0].focus({ preventScroll: true });
});
document.addEventListener('click', event => {
  if (nav.classList.contains('open') && !menu.contains(event.target)) setMenu(false);
});
document.addEventListener('keydown', event => {
  if (event.key === 'Escape' && nav.classList.contains('open')) {
    setMenu(false);
    menu.focus();
  }
});
document.addEventListener('focusin', event => {
  if (nav.classList.contains('open') && !event.target.closest('header')) setMenu(false);
});

function markSection() {
  const limit = document.documentElement.scrollHeight - 2;
  const last = window.scrollY + window.innerHeight >= limit;
  const threshold = Math.max(100, window.innerHeight * 0.33);
  const index = last ? links.length - 1 : sections.findLastIndex(
    section => section.getBoundingClientRect().top <= threshold
  );
  if (links[index]?.hasAttribute('aria-current')) return;
  links.forEach((link, i) => {
    if (i === index) link.setAttribute('aria-current', 'location');
    else link.removeAttribute('aria-current');
  });
}

function oldBookmark() {
  const fragment = location.hash;
  const target = /^#benchmarks(?:\/|$)/.test(fragment) ? '#why'
    : fragment === '#system' ? '#desktop' : fragment === '#manifesto' ? '#overview' : null;
  if (target) {
    history.replaceState(null, '', target);
    document.querySelector(target).scrollIntoView({ behavior: 'instant' });
  }
}
oldBookmark();
markSection();
window.addEventListener('hashchange', oldBookmark);
window.addEventListener('scroll', markSection, { passive: true });
window.addEventListener('resize', markSection);

// All tour frames come from the same Native UI renderer.
const apps = {
  files: ['Files open at Home with Documents selected', 'Open your home folder, organise projects and copy files between the workspace and supported USB drives.'],
  notepad: ['Notepad showing the C source for a timer window', 'Edit text or write C in Notepad. Type app c in Console to open this window example, then choose Run \u2192 Run x86-64 to try it.'],
  performance: ['Task Manager showing four CPU charts and RAM history', 'Press Ctrl+Shift+Esc to see running apps. Choose Performance for CPU and memory charts, or check Services, Drivers and Events.'],
  console: ['Local console showing available commands', 'Type help to see the local commands. Check network status or inspect attached hardware even when the PC is offline.'],
  devices: ['Device Manager showing the PCI and USB hardware tree', 'Open Device Manager in Settings to see your processor, memory and controllers. Expand the USB tree to find connected devices.']
};
const snapshot = document.querySelector('.demo .snapshot');
const description = document.querySelector('#app-description');
const appButtons = document.querySelectorAll('[data-app]');
const camera = snapshot.querySelector('img');
apps.computer = [camera.alt, description.textContent];
const imagePath = name => 'assets/' + name + '.webp?v=27';

for (const button of appButtons) {
  button.addEventListener('click', () => {
    const key = button.dataset.app;
    const [alt, text] = apps[key];
    for (const item of appButtons) item.setAttribute('aria-pressed', String(item === button));
    camera.alt = alt;
    camera.src = imagePath(key);
    snapshot.dataset.preview = key;
    description.textContent = text;
  });
}

const viewer = document.querySelector('#viewer');
const title = viewer.querySelector('h2');
const video = viewer.querySelector('video');
const pan = viewer.querySelector('.pan');
const frame = pan.querySelector('img');
const zoom = document.querySelector('#zoom');
const replay = viewer.querySelector('#replay');
const openBoot = viewer.querySelector('#open-boot');

function setScale(actual) {
  pan.classList.toggle('zoomed', actual);
  zoom.textContent = actual ? 'Fit screen' : 'Zoom in';
  // Keep the left edge of the active app in view on a phone.
  const left = { home: 0, computer: 152, files: 152, performance: 438, devices: 126, console: 330, notepad: 282 };
  const name = frame.dataset.name;
  const top = name === 'home' ? pan.scrollHeight : name === 'performance' ? 225 : 60;
  pan.scrollTo(actual ? left[name] ?? 0 : 0, actual ? top : 0);
}
zoom.addEventListener('click', () => setScale(!pan.classList.contains('zoomed')));
frame.addEventListener('click', () => setScale(false));

function playBoot() {
  replay.textContent = 'Replay';
  video.currentTime = 0;
  video.play().catch(error => {
    if (error.name !== 'AbortError') replay.textContent = 'Play';
  });
}
replay.addEventListener('click', playBoot);
// With multiple sources, browsers report failures on each source in turn.
video.lastElementChild.addEventListener('error', () => {
  replay.hidden = true;
  openBoot.hidden = video.hidden;
});

function preview(button) {
  const name = button.dataset.preview;
  const movie = !name;
  title.textContent = movie ? 'NativeOS.iso · x64 UEFI'
    : name === 'pi4' ? 'NativeOS · Raspberry Pi 4 in QEMU'
    : name === 'home' ? 'NativeOS desktop' : document.querySelector('.apps [aria-pressed=true] span').textContent;
  video.hidden = replay.hidden = !movie;
  openBoot.hidden = true;
  zoom.hidden = pan.hidden = movie;
  if (!movie) {
    const image = button.querySelector('img');
    frame.src = image.src;
    frame.alt = image.alt;
    frame.dataset.name = name;
  }
  viewer.showModal();
  if (movie) {
    if (video.networkState === video.NETWORK_NO_SOURCE) video.load();
    playBoot();
  } else {
    setScale(false);
  }
}
for (const button of document.querySelectorAll('[data-preview], #watch')) {
  button.addEventListener('click', () => preview(button));
}
viewer.querySelector('.close').addEventListener('click', () => viewer.close());
viewer.addEventListener('click', event => {
  if (event.target === viewer) viewer.close();
});
viewer.addEventListener('close', () => video.pause());

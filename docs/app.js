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
  const target = fragment.startsWith('#benchmarks/') ? '#benchmarks'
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
  files: ['Files open at Home with folders and a text file', 'Open your home folder, organise projects and copy files between the workspace and supported USB drives.'],
  notepad: ['Notepad editing a plain-text document', 'Edit short text files locally. If another window or an SFTP client changes a file while you work, Notepad warns you before saving.'],
  monitor: ['Monitor with separate charts for four CPU cores and memory', 'Follow each core as it picks up work and returns to idle. See memory use, the active clock and CPU temperature alongside the graphs.'],
  console: ['Local console showing available commands', 'Type help to see the local commands. Check network status or inspect attached hardware even when the PC is offline.'],
  devices: ['Device Manager showing the PCI and USB hardware tree', 'Open Device Manager in Settings to see your processor, memory and controllers. Expand the USB tree to find connected devices.']
};
const snapshot = document.querySelector('.snapshot');
const description = document.querySelector('#app-description');
const appButtons = document.querySelectorAll('[data-app]');
const camera = snapshot.querySelector('img');
apps.computer = [camera.alt, description.textContent];
const imagePath = name => 'assets/' + name + '.webp';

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

function setScale(actual) {
  pan.classList.toggle('zoomed', actual);
  zoom.textContent = actual ? 'Fit screen' : 'Zoom in';
  // Keep the left edge of the active app in view on a phone.
  const left = { home: 0, computer: 110, files: 230, monitor: 270, devices: 200, console: 245, notepad: 260 };
  pan.scrollTo(actual ? left[frame.dataset.name] : 0, actual ? 60 : 0);
}
zoom.addEventListener('click', () => setScale(!pan.classList.contains('zoomed')));
frame.addEventListener('click', () => setScale(false));

function preview(button) {
  const name = button.dataset.preview;
  const movie = !name;
  title.textContent = movie ? 'Native startup animation'
    : name === 'home' ? 'Native desktop' : document.querySelector('.apps [aria-pressed=true] span').textContent;
  video.hidden = !movie;
  zoom.hidden = pan.hidden = movie;
  if (!movie) {
    frame.src = imagePath(name);
    frame.alt = button.querySelector('img').alt;
    frame.dataset.name = name;
  }
  viewer.showModal();
  if (movie) {
    video.currentTime = 0;
    video.play().catch(() => { /* The player also has manual controls. */ });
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

// Matched windows from comparison.csv in the public measurement archive.
const loads = {
  loaded: [331, 586, '200,000 matched deadlines per build, with three workers active'],
  idle: [298, 573, '100,000 deadlines per build, with all three workers idle']
};
const switches = document.querySelectorAll('[data-load]');
for (const button of switches) {
  button.addEventListener('click', () => {
    const [current, previous, caption] = loads[button.dataset.load];
    for (const item of switches) item.setAttribute('aria-pressed', String(item === button));
    document.querySelector('#now').value = current;
    document.querySelector('#then').value = previous;
    document.querySelector('#latest').textContent = current + ' ns';
    document.querySelector('#prior').textContent = previous + ' ns';
    document.querySelector('#chart-caption').textContent = 'Median lateness across ' + caption + '. Lower is better.';
  });
}

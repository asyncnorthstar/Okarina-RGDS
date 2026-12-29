// Downloads and both installation guides also work without JavaScript.
(() => {
  for (const button of document.querySelectorAll("[data-copy]")) {
    const label = button.textContent;
    const messages = button.closest(".source").dataset;
    let reset;
    button.addEventListener("click", async () => {
      const target = document.querySelector(button.dataset.copy);
      if (!target) return;
      try {
        await navigator.clipboard.writeText(target.textContent.trim());
        button.textContent = messages.copied;
      } catch {
        const range = document.createRange();
        range.selectNodeContents(target);
        getSelection().removeAllRanges();
        getSelection().addRange(range);
        button.textContent = messages.selected;
      }
      clearTimeout(reset);
      reset = setTimeout(() => { button.textContent = label; }, 1800);
    });
  }

  const nav = document.querySelector(".top nav");
  const links = [...nav.querySelectorAll("a")];
  const menu = document.querySelector(".menu-button");
  const languages = document.querySelector(".languages");
  const closeMenu = () => menu.setAttribute("aria-expanded", "false");
  menu.hidden = false;
  menu.addEventListener("click", () => {
    const opening = menu.getAttribute("aria-expanded") !== "true";
    menu.setAttribute("aria-expanded", opening);
    if (opening) links[0].focus({ preventScroll: true });
  });
  const dismiss = event => {
    const follow = event.type === "click" && event.target.closest("a");
    if (follow || !languages.contains(event.target)) languages.open = false;
    if (follow || (!menu.contains(event.target) && !nav.contains(event.target))) closeMenu();
  };
  document.addEventListener("click", dismiss);
  document.addEventListener("focusin", dismiss);
  document.addEventListener("keydown", event => {
    if (event.key !== "Escape") return;
    if (languages.open) {
      languages.open = false;
      languages.querySelector("summary").focus();
    } else if (menu.getAttribute("aria-expanded") === "true") {
      closeMenu();
      menu.focus();
    }
  });
  const sections = links.map(link => document.getElementById(link.hash.slice(1)));
  let active;
  const alignLine = () => {
    nav.style.setProperty("--line-x", active.offsetLeft + "px");
    nav.style.setProperty("--line-width", active.offsetWidth + "px");
  };
  const mark = () => {
    const atEnd = scrollY > 0 && scrollY + innerHeight >= document.documentElement.scrollHeight - 1;
    let index = sections.length - 1;
    while (!atEnd && index > 0 && sections[index].getBoundingClientRect().top > innerHeight * .35) index--;
    if (active === links[index]) return;
    active?.removeAttribute("aria-current");
    active = links[index];
    active.setAttribute("aria-current", "true");
    alignLine();
  };
  addEventListener("scroll", mark, { passive: true });
  addEventListener("resize", () => { mark(); alignLine(); });

  const guides = [...document.querySelectorAll("#install .guide")];
  // Keep the current section and the selected installation guide across languages.
  languages.addEventListener("toggle", () => {
    if (!languages.open) return;
    // Scrolling can leave an earlier section in the URL.
    const target = document.getElementById(location.hash.slice(1));
    const bounds = target?.getBoundingClientRect();
    const inView = bounds && target.id !== "main" && bounds.top < innerHeight && bounds.bottom > nav.parentElement.offsetHeight;
    let hash = inView ? location.hash : active.hash;
    if (hash === "#install" || hash.startsWith("#install-")) {
      hash = "#" + guides.find(guide => !guide.hidden).id;
    }
    if (hash === "#main") hash = "";
    for (const link of languages.querySelectorAll("a")) link.hash = hash;
  });
  const platforms = document.querySelector(".platforms");
  const choices = platforms.querySelectorAll("a");
  const showGuide = (current) => {
    for (const guide of guides) guide.hidden = guide !== current;
    for (const link of choices) {
      if (link.hash === "#" + current.id) link.setAttribute("aria-current", "location");
      else link.removeAttribute("aria-current");
    }
  };

  // Select the matching guide without moving the visitor away from the download.
  for (const download of document.querySelectorAll(".package .download")) {
    const link = download.closest(".package").querySelector(".guide-link");
    download.addEventListener("click", () => showGuide(document.getElementById(link.hash.slice(1))));
  }

  const openTarget = () => {
    const target = document.getElementById(location.hash.slice(1));
    if (target?.tagName === "DETAILS") target.open = true;
    if (guides.includes(target)) {
      showGuide(target);
      // Keep the switch in place when it is already near the top of the viewport.
      const top = platforms.getBoundingClientRect().top;
      if (top < nav.parentElement.offsetHeight || top > innerHeight * .4) target.scrollIntoView();
    }
    mark();
  };
  // A download can change the guide while the URL still names the previous one.
  for (const link of document.querySelectorAll('a[href^="#install-"]')) {
    link.addEventListener("click", () => {
      if (link.hash === location.hash) openTarget();
    });
  }
  showGuide(guides[0]);
  addEventListener("hashchange", openTarget);
  openTarget();
  document.fonts.ready.then(alignLine);

  // Stagger only items entering together. A single column never waits for previous rows.
  if ("IntersectionObserver" in window && matchMedia("(prefers-reduced-motion: no-preference)").matches) {
    const reveal = new IntersectionObserver(entries => {
      let delay = 0;
      for (const entry of entries) {
        if (!entry.isIntersecting) continue;
        reveal.unobserve(entry.target);
        entry.target.style.setProperty("--delay", delay + "ms");
        entry.target.classList.replace("waiting", "revealed");
        delay += 65;
      }
    });
    for (const item of document.querySelectorAll("#features .needs > div")) {
      item.classList.add("waiting");
      reveal.observe(item);
    }
  }

  // Keep the original file links for modified clicks and browsers without modal dialogs.
  const viewer = document.querySelector(".lightbox");
  if (!viewer.showModal) return;
  const image = new Image();
  viewer.append(image);
  for (const link of document.querySelectorAll(".screens a")) {
    link.setAttribute("aria-haspopup", "dialog");
    link.addEventListener("click", event => {
      if (event.ctrlKey || event.metaKey || event.shiftKey || event.altKey || event.button !== 0) return;
      event.preventDefault();
      const thumbnail = link.querySelector("img");
      const platform = link.closest(".guide").querySelector("h3").textContent;
      viewer.querySelector("#screen-title").textContent = platform + " · " + (link.textContent.trim() || viewer.dataset.screenshot);
      viewer.querySelector("a").href = link.href;
      image.alt = thumbnail.alt;
      image.src = link.href;
      viewer.showModal();
    });
  }
  viewer.addEventListener("click", event => {
    if (event.target === viewer) viewer.close();
  });
})();

// The letters occlude the rear flight paths. The same light positions tint the
// face of each letter and mask a brighter, narrow outline along its edges.
(() => {
  const logo = document.querySelector(".logo");
  const word = logo?.querySelector(".wordmark");
  if (!word || !("IntersectionObserver" in window) || !CSS.supports("background-clip", "text")) return;
  const motion = matchMedia("screen and (prefers-reduced-motion: no-preference) and (forced-colors: none)");
  const layer = (parent, name) => {
    const element = document.createElement("i");
    element.className = name;
    element.setAttribute("aria-hidden", "true");
    parent.append(element);
    return element;
  };
  if (CSS.supports("mask-image", "linear-gradient(black, transparent)")) {
    layer(word, "rim").dataset.text = word.textContent;
  }

  // Flight centres in em from the top centre of the wordmark, and relative sizes.
  // The O centre is measured in the bundled Cinzel Bold at line-height .95.
  const flies = [
    [-2.87, .46, .52], [-1.864, .427, 1], [-1.16, .91, .61], [-1.04, .14, .8],
    [-.56, .75, .91], [.08, .18, .52], [.61, .7, .68], [1.12, .17, 1],
    [1.67, .83, .54], [2.21, .3, .88], [2.87, .63, .49]
  ].map(([x, y, size], i) => {
    const phase = i * 2.4;
    return { dot: layer(logo, "firefly"), x, y, size, phase, speed: .52 + .16 * Math.sin(phase),
      throughO: i === 1, nextMote: phase % 1 };
  });

  let visible = false, frame, last = 0, elapsed = 0;
  const draw = now => {
    frame = requestAnimationFrame(draw);
    if (now - last < 30) return;
    elapsed += Math.min(now - last, 80) / 1000;
    last = now;
    const time = elapsed + 2;
    const lights = [];
    for (const fly of flies) {
      const { dot, x, y, size, phase, speed } = fly;
      const pulse = Math.sin(1.83 * time + phase + .84 * Math.sin(1.5 * (time * speed + phase)));
      let glow = .2 + .8 * (.5 + .5 * pulse) ** 2;
      let dx, dy, scale = size, behind = size < .7;
      if (fly.throughO) {
        // Pass behind the left stroke, come forward inside the opening and loop over the top.
        const cycle = elapsed * 2 * Math.PI / 17;
        const angle = cycle + .18 * Math.sin(2 * cycle);
        dx = x - .55 * Math.cos(angle);
        dy = y - .25 + .28 * Math.sin(angle) + .12 * Math.sin(2 * angle);
        behind = Math.cos(angle) > 0;
        scale = 1 - .24 * Math.cos(angle);
        glow = Math.max(glow, .52 + .42 * Math.sin(angle));
      } else {
        // Slow to a hover at different points without changing the mean flight speed.
        const t = .75 * time * speed + phase;
        const angle = t + .45 * Math.sin(2 * t + phase);
        dx = x + .36 * Math.sin(angle) + .08 * Math.cos(2.7 * angle);
        dy = y + .24 * Math.cos(1.63 * angle) + .05 * Math.sin(3.2 * angle);
      }
      const left = dx.toFixed(3) + "em", top = dy.toFixed(3) + "em";
      const position = `translate(${left}, ${top}) translate(-50%, -50%)`;
      dot.classList.toggle("behind", behind);
      dot.style.transform = `${position} scale(${scale})`;
      dot.style.opacity = glow;
      const radius = (scale * .58).toFixed(3) + "em";
      lights.push(`radial-gradient(circle ${radius} at calc(50% + ${left}) ${top}, rgb(255 253 207 / ${glow.toFixed(2)}), 40%, transparent)`);
      if (glow > .58 && elapsed > fly.nextMote) {
        const mote = layer(logo, behind ? "mote behind" : "mote");
        mote.style.transform = position;
        mote.style.setProperty("--drift", `${.08 * Math.sin(time * 7 + phase)}em`);
        mote.addEventListener("animationend", () => mote.remove(), { once: true });
        fly.nextMote = elapsed + .3 + .2 * Math.random();
      }
    }
    word.style.setProperty("--lights", lights.join(","));
  };
  const update = () => {
    cancelAnimationFrame(frame);
    const active = motion.matches && visible && !document.hidden;
    logo.classList.toggle("lit", active);
    if (active) frame = requestAnimationFrame(draw);
    else {
      word.style.removeProperty("--lights");
      for (const mote of logo.querySelectorAll(".mote")) mote.remove();
    }
  };
  new IntersectionObserver(([entry]) => {
    visible = entry.isIntersecting;
    update();
  }).observe(logo);
  motion.addEventListener("change", update);
  document.addEventListener("visibilitychange", update);
})();

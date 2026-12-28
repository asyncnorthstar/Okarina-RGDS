// Downloads and both installation guides also work without JavaScript.
(() => {
  for (const button of document.querySelectorAll("[data-copy]")) {
    button.addEventListener("click", async () => {
      const target = document.querySelector(button.dataset.copy);
      if (!target) return;
      try {
        await navigator.clipboard.writeText(target.textContent.trim());
        button.textContent = "Copied";
      } catch {
        const range = document.createRange();
        range.selectNodeContents(target);
        getSelection().removeAllRanges();
        getSelection().addRange(range);
        button.textContent = "Selected";
      }
      setTimeout(() => { button.textContent = "Copy"; }, 1800);
    });
  }

  const nav = document.querySelector(".top nav");
  const links = [...nav.querySelectorAll("a")];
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
      if (top < nav.offsetHeight || top > innerHeight * .4) target.scrollIntoView();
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
      viewer.querySelector("#screen-title").textContent = platform + " · " + (link.textContent.trim() || "Screenshot");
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

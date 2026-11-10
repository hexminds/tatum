
      // 侧边栏滚动高亮
      const links = Array.from(document.querySelectorAll('.toc a'));
      const map = new Map(links.map(a => [a.getAttribute('href').slice(1), a]));
      const sections = Array.from(document.querySelectorAll('section.block[id], .hero[id]'))
        .filter(el => map.has(el.id));

      const obs = new IntersectionObserver((entries) => {
        entries.forEach(e => {
          const link = map.get(e.target.id);
          if (!link) return;
          if (e.isIntersecting) {
            links.forEach(a => a.classList.remove('active'));
            link.classList.add('active');
          }
        });
      }, { rootMargin: '-20% 0px -70% 0px', threshold: 0 });

      sections.forEach(s => obs.observe(s));
    
APPS := arxiv sift notes

.PHONY: all test clean install uninstall zathura-hl

all test clean install uninstall:
	@for app in $(APPS); do \
		echo "== $$app"; \
		$(MAKE) -C $$app $@ || exit 1; \
	done

# Desktop fork (meson/GTK), deliberately outside `all`: it lives in its own
# checkout and needs poppler-glib built locally.
ZATHURA_HL ?= $(abspath ../zathura-hl)

zathura-hl:
	@test -d $(ZATHURA_HL) || { echo "$(ZATHURA_HL) not found; clone the fork next to torg" >&2; exit 1; }
	cd $(ZATHURA_HL) && LD_LIBRARY_PATH=$(ZATHURA_HL)/vendor/poppler-install/lib \
		ninja -C zathura/build-hl && LD_LIBRARY_PATH=$(ZATHURA_HL)/vendor/poppler-install/lib \
		ninja -C zathura-pdf-poppler/build-hl

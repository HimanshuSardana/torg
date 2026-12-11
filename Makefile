APPS := arxiv sift notes

.PHONY: all test clean install uninstall

all test clean install uninstall:
	@for app in $(APPS); do \
		echo "== $$app"; \
		$(MAKE) -C $$app $@ || exit 1; \
	done

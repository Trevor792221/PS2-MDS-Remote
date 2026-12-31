all:
	$(MAKE) -C iop
	$(MAKE) -C ee
clean:
	$(MAKE) -C iop clean
	$(MAKE) -C ee clean
.PHONY: all clean

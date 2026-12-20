# Build FlintOS Chinese Manuals (XeLaTeX + xeCJK)
LATEXMK ?= latexmk
BUILD_DIR := build

OP_TEX   := operation-manual.tex
FN_TEX   := function-manual.tex
OP_PDF   := FlintOS-HP39GII-Operation-Manual.pdf
FN_PDF   := FlintOS-HP39GII-Function-Manual.pdf

.PHONY: all operation function clean distclean

all: operation function

operation: $(OP_PDF)

function: $(FN_PDF)

$(OP_PDF): $(OP_TEX) flintos-manual.sty $(wildcard chapters/op_*.tex) $(wildcard ../Images/screen_*.png)
	@mkdir -p $(BUILD_DIR)
	$(LATEXMK) -xelatex -outdir=$(BUILD_DIR) $(OP_TEX)
	cp -f $(BUILD_DIR)/$(basename $(OP_TEX)).pdf $(OP_PDF)

$(FN_PDF): $(FN_TEX) flintos-manual.sty $(wildcard chapters/fn_*.tex)
	@mkdir -p $(BUILD_DIR)
	$(LATEXMK) -xelatex -outdir=$(BUILD_DIR) $(FN_TEX)
	cp -f $(BUILD_DIR)/$(basename $(FN_TEX)).pdf $(FN_PDF)

clean:
	rm -rf $(BUILD_DIR)

distclean: clean
	rm -f $(OP_PDF) $(FN_PDF)

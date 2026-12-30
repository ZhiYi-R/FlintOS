# Build FlintOS Chinese Manuals (XeLaTeX + xeCJK)
LATEXMK ?= latexmk
BUILD_DIR := build

OP_TEX   := operation-manual.tex
FN_TEX   := function-manual.tex
OP_PDF   := FlintOS-Operation-Manual.pdf
FN_PDF   := FlintOS-Function-Manual.pdf
LATEXMK_FLAGS := -xelatex -interaction=nonstopmode -halt-on-error -file-line-error

.PHONY: all operation function clean distclean

all: operation function

operation: $(OP_PDF)

function: $(FN_PDF)

$(OP_PDF): $(OP_TEX) flintos-manual.sty $(wildcard chapters/op_*.tex) $(wildcard ../Images/screen_*.png)
	@mkdir -p $(BUILD_DIR)/operation
	$(LATEXMK) $(LATEXMK_FLAGS) -outdir=$(BUILD_DIR)/operation $(OP_TEX)
	cp -f $(BUILD_DIR)/operation/$(basename $(OP_TEX)).pdf $(OP_PDF)

$(FN_PDF): $(FN_TEX) flintos-manual.sty $(wildcard chapters/fn_*.tex)
	@mkdir -p $(BUILD_DIR)/function
	$(LATEXMK) $(LATEXMK_FLAGS) -outdir=$(BUILD_DIR)/function $(FN_TEX)
	cp -f $(BUILD_DIR)/function/$(basename $(FN_TEX)).pdf $(FN_PDF)

clean:
	rm -rf $(BUILD_DIR)

distclean: clean
	rm -f $(OP_PDF) $(FN_PDF)

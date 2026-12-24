# lean.sh: of a films' log only what a row needs
grep -v "warn\|uninit\|-->\|^ \|---\|^[0-9]* |\|shapes built" | sed -E 's/"(cells|cells sown|cells, 1000s|clear|copy|put|mean|mean of few|list|lit at step[^"]*|samples a pixel|frames|paths_a_pixel_a_frame)":\[?[0-9.]*(,[0-9]*\])?,?//g'

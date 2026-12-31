// the running example of ARCHITECTURE.md, a call and a global vector
main() {
  auto x;
  extrn scores;
  x = add(scores[1], 3);
  printf("%d\n", x);
}

add(a, b) {
  return(a + b);
}

scores [3] 10, 20, 30;

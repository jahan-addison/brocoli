main() {
  auto x;
  extrn scores;
  x = add(scores[1], 3);
}

add(a, b) {
  return(a + b);
}

scores [3] 10, 20, 30;

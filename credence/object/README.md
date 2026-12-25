# Object Table

The functions, stack frames, vectors, unions, and globals of a program.

* [Semantic analysis](/credence/language/hir/analysis/analysis.h) defines its functions, vectors, unions, and globals
* The [`ir::Frame_Visitor`](/credence/ir/visitor.h) defines the labels and locals of each frame, and inserts the value of each assignment
* The backends allocate and address memory from it

See [`table.h`](/credence/object/table.h) for the table, [`definition.h`](/credence/object/definition.h) for the definitions, which are const after the HIR, [`frame.h`](/credence/object/frame.h) for a function's frame, its local vectors, and its union variables, and [`vector.h`](/credence/object/vector.h) for a vector's storage.

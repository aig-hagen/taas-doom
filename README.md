# taas-doom
Matthias Thimm

taas-doom decides skeptical acceptance of an argument under preferred semantics (DS-PR) in abstract argumentation frameworks.

## Build

A C++20 compiler and `make` are required. There are no other dependencies: the SAT solvers CaDiCaL 2.1.3 and Glucose 4.2.1 are included in `lib/` and compiled along.

```
make
```

The binary is `build/taas-doom`.

## Usage

```
build/taas-doom                               # version and author
build/taas-doom --problems                    # supported problems: [DS-PR]
build/taas-doom -p DS-PR -f <file> -a <arg>   # is <arg> skeptically accepted?
```

Input is the ICCMA'23 format (`p af <n>`, then one attack `<i> <j>` per line, `#` for comments). The answer is `YES`, or `NO` followed by a witness `w <arguments>`: a preferred extension without `<arg>`, or an admissible set attacking it.

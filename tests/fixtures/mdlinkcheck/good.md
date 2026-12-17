# Self-test — every link here must resolve

Fixture for `tools/host/mdlinkcheck` (run by `make docs`). Not documentation.

## Same

## Same

### `code` and [a link](other.md) in a heading

<a id="custom-id"></a>

- [dash heading](#self-test--every-link-here-must-resolve)
- [first duplicate](#same) and [second duplicate](#same-1)
- [code and link heading](#code-and-a-link-in-a-heading)
- [HTML id](#custom-id)
- [other file](other.md), [its heading](other.md#other-heading---2), [a folder](./), [image](other.md)
- [web](https://example.com/missing.md), [mail](mailto:nobody@example.com)
- Inside a code span: `[ignored](missing.md)`

```text
[ignored](missing.md)
```

[ref]: other.md#other-heading---2

# lang_doc_struct.ttm API

## Point (`struct`, 5:2)

2D point record in natural alignment.

- Type: record
- Fields:
  - `x` (`word`)
  - `y` (`word`)

## Outer (`struct`, 13:2)

Outer record with a nested point and packed tail.

- Fields:
  - `origin` (`Point`)
  - `tag` (`byte`)

## Empty (`struct`, 20:2)

Empty struct documented through an explicit target.


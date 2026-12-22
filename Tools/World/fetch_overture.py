"""Download the Maltese islands from Overture Maps (anonymous S3, no account): buildings, roads, infrastructure, land use.
Usage: python3 Tools/World/fetch_overture.py <out folder> [release]   (pip install pyarrow shapely)"""
import os, sys
import pyarrow.dataset as ds, pyarrow.fs as fs, pyarrow.parquet as pq

out = sys.argv[1]
rel = sys.argv[2] if len(sys.argv) > 2 else "2026-12-16.0"
os.makedirs(out, exist_ok=True)
s3 = fs.S3FileSystem(anonymous=True, region="us-west-2")
bb = (ds.field("bbox", "xmin") > 14.1) & (ds.field("bbox", "xmax") < 14.62) & (ds.field("bbox", "ymin") > 35.76) & (ds.field("bbox", "ymax") < 36.12)
for theme, typ, name, cols in (("buildings", "building", "buildings", ["geometry", "height", "num_floors", "class"]),
                               ("transportation", "segment", "roads", ["geometry", "class", "subtype"]),
                               ("base", "infrastructure", "infra", ["geometry", "class", "subtype"]),
                               ("base", "land_use", "landuse", ["geometry", "class", "subtype"])):
    d = ds.dataset(f"overturemaps-us-west-2/release/{rel}/theme={theme}/type={typ}", filesystem=s3, format="parquet")
    t = d.to_table(filter=bb, columns=cols)
    pq.write_table(t, os.path.join(out, name + ".parquet"))
    print(name, t.num_rows)

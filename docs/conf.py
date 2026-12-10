"""Sphinx configuration for the Baywatch docs."""

project = "Baywatch"
author = "anandautam1"
copyright = "2026, anandautam1"

extensions = [
    "myst_parser",
    "sphinx_copybutton",
]

source_suffix = {".md": "markdown", ".rst": "restructuredtext"}
root_doc = "index"
exclude_patterns = ["_build", "README.md", "Thumbs.db", ".DS_Store"]

myst_enable_extensions = ["colon_fence", "deflist", "tasklist"]
myst_heading_anchors = 3

html_theme = "furo"
html_title = "Baywatch: garage bay camera"
html_extra_path = ["llms.txt"]
html_theme_options = {
    "source_repository": "https://github.com/anandautam1/baywatch/",
    "source_branch": "main",
    "source_directory": "docs/",
    "light_css_variables": {
        "color-brand-primary": "#2b2f33",
        "color-brand-content": "#8a6d00",
    },
}

# TextSuggest
### Universal Autocomplete

**TextSuggest 4.0.3 released: now 100x faster (thanks to C++)**

Autocomplete, text expansion, etc, in all GUI apps (on X11).

TextSuggest supports [multiple languages](#other-languages) and [extensions](#extensions).

![TextSuggest in action](img/demo.png)

Licensed under the [GNU GPL 3](https://www.gnu.org/licenses/gpl.txt). TextSuggest is free as in freedom.

[Acknowledgements for the dictionaries.](#dictionary-credits)

## Overview

TextSuggest is a program that shows completions for the word selected or (optionally) currently being typed.

It is generally bound to a keyboard shortcut.

## Features

Click on these for more info:

<details><summary><b>Fast</b></summary><br>
<p><br /><br>
TextSuggest is extremely fast. It does a fuzzy search of the full included English dictionary in 0.0005 seconds.<br>
</p><br>
</details> <br /></p>
<p><details><summary><b>Universal Autocomplete</b></summary><br>
<p><br /><br>
TextSuggest can provide autocomplete in any GUI app on X11.<br>
</p><br>
</details> <br /></p>
<p><details><summary><b>Text Expansions, and more</b></summary><br>
<p><br /><br>
TextSuggest can handle a range of expansions.</p>
<p><h3>Custom words</h3></p>
<p>Simply add them to <code>~/.config/textsuggest/custom-words.json</code> in a JSON format like this:</p>
<pre><code>{
    "custom": "Expansion",
    "another": "Another expansion"
}
</code></pre>
<p>and whenever ‘custom’ is typed, ‘Expansion’ will be typed. Similarly for ‘another’ (‘Another expansion’).</p>
<p>Whenever you type an unknown word, it is automatically added to your custom words file.</p>
<h3><a></a>Commands</h3>
<p>Inserts the output of a command:</p>
<pre><code>$ls -l
</code></pre>
<p>when typed into a TextSuggest window, will insert output of <code>ls -l</code> as if it was run in a shell.</p>
<h4><a></a>Custom words + Commands</h4>
<p>Add in <code>~/.config/textsuggest/custom-words.json</code>:</p>
<pre><code>"custom": "$ command --opts"
</code></pre>
<p>and whenever you type ‘custom’ into TextSuggest, the output of <code>command --opts</code> will be inserted.</p>
<h3><a></a>Math</h3>
<p>Simply type into TextSuggest:</p>
<pre><code>= 2 + 3
</code></pre>
<p>And ‘5’ will be inserted. You can do any math expression that Python supports.</p>
<p>You can also use any function in the Python <a href="https://docs.python.org/3/library/math.html"><code>math</code></a> library, for example <code>= sqrt(25)</code> for √25.</p>
<h4><a></a>Custom Words + Math</h4>
<p>Add in <code>~/.config/textsuggest/custom-words.json</code>:</p>
<pre><code>"custom": "= 2 + 3"
</code></pre>
<p>And whenever you type ‘custom’ into TextSuggest, 5 will be inserted.</p>
<p></p><br>
</details> <br /></p>
<p><details><summary><b>Fuzzy Matching</b></summary><br>
<p><br /><br>
TextSuggest supports very fast and intuitive fuzzy matching, so that you don’t have to type the entire word, only portions.</p>
<p>For example, as the screenshot at the top shows, <code>inting</code> shows suggestions for <code>interesting</code>, <code>painting</code> and so on, in order of best match.<br>
</p><br>
</details> <br /></p>
<p><details><summary><b>Extensions</b></summary><br>
<p><br /><br>
TextSuggest supports powerful <em>processors</em> for extensions.</p>
<p>A processor <em>processes</em> text before handing it over to TextSuggest to type it out.<br>
By default TextSuggest has two processors, [<code>command</code>] and [<code>math_expression</code>] (see the above <em>Text Expansions</em> section).</p>
<h3><a></a>Making your own extension</h3>
<p>A <em>processor</em> is a simple script/executable (any language), that <em>must</em> respond to <code>matches {text}</code> and <code>process {text}</code> as command line arguments.</p>
<p>Look into this example, written in Python (you can use any language, as long as it is an executable):</p>
<pre><code class="language-python">import sys

if sys.argv[1] == "matches":
    # Exit (sys.exit()) with 0 (yes) or 1 (no): whether this processor should process 'text' or not.
    # For example, the command processor has it like this:
    #     if text.startswith('$'):
    #         sys.exit(0)  # should process
    #     else:
    #         sys.exit(1)  # should not process

if sys.argv[1] == "process":
    text = sys.argv[2]
    # Do something with 'text' and print() it.
    # This is what will be finally typed.
</code></pre>
<p>Make one based on the sample above, and place it in <code>~/.config/textsuggest/processors/</code>.</p>
<p>File must be executable (<code>chmod a+x ~/.config/textsuggest/processors/YOUR_PROCESSOR</code>).</p>
<p>Processors in <code>~/.config/textsuggest/processors</code> take precedence over those in <code>/usr/share/textsuggest/processors</code>, in case of a name or match conflict.<br>
</p><br>
</details> <br /></p>
<p><details><summary><b>History</b></summary><br>
<p><br /><br>
TextSuggest supports storing history of suggestions used. More-used suggestions will rise to the top.</p>
<p>History can be disabled using the <code>--no-history</code> option.</p>
<p>You can remove a word from history, by pressing <kbd>Shift+Delete</kbd>, or in the file <code>~/.config/textsuggest/history.json</code><br>
</p><br>
</details> <br /></p>
<p><details><summary><b>“Ignore” Certain Words</b></summary><br>
<p><br /><br>
You can tell TextSuggest to <em>never</em> show some words conveniently through</p>
<ul>
<li><kbd>Ctrl+Shift+Delete</kbd></li>
<li>or in the file <code>~/.config/textsuggest/ignore.json</code><br>
</p><br>
</details> <br /></li>
</ul>
<p><details><summary><b>Keyboard Shortcuts</b></summary><br>
<p><br /><br>
While browsing the list of suggestions, press</p>
<ul>
<li><kbd>Alt+Enter</kbd> to type it without processing.</li>
<li><kbd>Shift+Delete</kbd> to remove it from your history.</li>
<li><kbd>Ctrl+Shift+Delete</kbd> to add it to the ignore list (i.e. will never show up in suggestions)<br>
</p><br>
</details> <br /></li>
</ul>
<p><details><summary><b>Native UI</b></summary><br>
<p><br /><br>
Unlike many apps, TextSuggest has a fast, entirely native user interface written in Qt 5 and C++.</p>
<p>Custom third-party UIs can also be easily made by other developers if they wish.<br>
</p><br>
</details> <br /></p>
<p><details><summary><b>Multiple Languages</b></summary><br>
<p><br /></p>
<p><strong><em>All languages</em></strong> <em>are supported!</em></p>
<p>English dictionary are provided by default. Please search online for dictionaries of your language.</p>
<p>By default, only the English dictionary will be used. Use <code>--language={your_language}</code> option to change this.</p>
<p>Then TextSuggest will use <code>{your_language}.txt</code> file(s) in <code>/usr/share/textsuggest/dictionaries/</code> (if they exist).</p>
<p>For example, if you want TextSuggest to use, let us say, English and Telugu dictionaries:</p>
<pre><code class="language-bash">$ textsuggest --language=English --language=Telugu
</code></pre>
<p>and so on (note that <code>--language=English,Telugu</code> or <code>--language English Telugu</code> will not work, you must specify <code>--language</code> flag for each).</p>
<p>TextSuggest also has an optional feature to auto-detect your language from your keyboard layout. Use <code>--auto-detect-language</code> option for this.</p>
<p>TextSuggest can auto-detect language from following keyboard layouts:</p>
<ul>
<li><code>bd</code> → Bangla</li>
<li><code>us</code> → English</li>
<li><code>uk</code> → English</li>
<li><code>gb</code> → English</li>
<li><code>cn</code> → Chinese</li>
<li><code>ar</code> → Arabic</li>
<li><code>tw</code> → Chinese</li>
<li><code>de</code> → German</li>
<li><code>jp</code> → Japanese</li>
<li><code>ru</code> → Russian</li>
<li><code>es</code> → Spanish</li>
<li><code>se</code> → Swedish</li>
<li><code>fi</code> → Finnish</li>
<li><code>kr</code> → Korean</li>
<li><code>pk</code> → Urdu</li>
<li><code>fr</code> → French</li>
<li><code>gr</code> → Greek</li>
<li><code>ua</code> → Ukrainian</li>
</ul>
<p><em>Even if your language is not listed above, that only means that TextSuggest will not be able to auto-detect it from your keyboard<br>
layout! You can still specify it manually using <code>--language={your_language}</code> and it will work!</em></p>
<p></p><br>
</details>


## Installation

  1. [Download the latest release](https://gitlab.com/bharadwaj-raju/TextSuggest/tags), then extract it.

  2. Run:

```bash
$ cd {path to extracted files}
$ sudo sh auto-install.sh
```

The `auto-install.sh` will try to install dependencies using your distro's package manager.

If you don't want that, please run `sh build.sh` then `sudo sh install.sh`.


**Now, see [Usage](#usage)**


## Usage

Run the command `textsuggest-server` in the background, and set it to run on startup.

Set the command `textsuggest` to a keyboard shortcut. Type a word, select it, press the shortcut and TextSuggest will give you autocomplete.

This offers the most basic use of TextSuggest. For more, see [options](#options) and click on the [features](#features).

## Uninstallation

Use `sudo ./install.sh --uninstall`.

## Options

    $ textsuggest --help
	usage: textsuggest [options]

	TextSuggest — universal autocomplete

	optional arguments:

	  -h, --help            show this help message and exit

	  --word WORD [...]
	                        Specify word to give suggestions for. Default: all words.

	  --no-history          Disable the frequently-used words history (stored in ~/.config/textsuggest/history.json)

	  --language languages [...]
	                        Set language(s). Default: English. See also: --auto-detect-language.

	  --auto-detect-language
	                        Auto-detect language from keyboard layout.

	  --selection           Show suggestions for currently selected word. See also: --auto-selection

	  --auto-selection [beginning|middle|end]
	                        Automatically select word under cursor and suggest. Ignored if --no-selection.

	  --custom-words-only   Show custom words only.

	  --no-processing       Disable using of any processors.

	  -v, --version         Print version and license information.



## Dictionary Credits

- English:
  Oxford 3k wordlist (filtered to only include words with >= 5 chars)

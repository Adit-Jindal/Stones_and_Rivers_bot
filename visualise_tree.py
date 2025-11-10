#!/usr/bin/env python3
"""
Minimax Tree Visualizer
Converts JSON log files into interactive HTML visualizations
"""

import json
from shutil import move
import sys
from pathlib import Path
import webbrowser  # <--- ADD THIS IMPORT

def format_move(move):
    """Format move dict into readable string"""
    action = move.get('action', '')
    
    if not action:
        return "No move"
    
    if action == 'move':
        from_pos = move.get('from', [])
        to_pos = move.get('to', [])
        if len(from_pos) == 2 and len(to_pos) == 2:
            return f"Move ({from_pos[0]},{from_pos[1]}) → ({to_pos[0]},{to_pos[1]})"
        return "Move (invalid)"
    
    elif action == 'push':
        from_pos = move.get('from', [])
        to_pos = move.get('to', [])
        pushed = move.get('pushed_to', [])
        if len(from_pos) == 2 and len(to_pos) == 2 and len(pushed) == 2:
            return f"Push ({from_pos[0]},{from_pos[1]}) → ({to_pos[0]},{to_pos[1]}) [pushes to ({pushed[0]},{pushed[1]})]"
        return "Push (invalid)"
    
    elif action == 'flip':
        from_pos = move.get('from', [])
        orientation = move.get('orientation', 'unknown')
        if len(from_pos) == 2:
            if orientation in ['horizontal', 'vertical']:
                return f"Flip ({from_pos[0]},{from_pos[1]}) to {orientation}"
            else:
                return f"Flip ({from_pos[0]},{from_pos[1]}) to stone"
        return "Flip (invalid)"
    
    elif action == 'rotate':
        from_pos = move.get('from', [])
        if len(from_pos) == 2:
            return f"Rotate ({from_pos[0]},{from_pos[1]})"
        return "Rotate (invalid)"
    
    else:
        return f"{action} (unknown)"

def format_heuristics(heuristics):
    """Format heuristics dict into HTML table"""
    rows = []
    total = 0
    for name, value in heuristics.items():
        rows.append(f"<tr><td>{name}</td><td>{value:.2f}</td></tr>")
        if name != "Total":  # Avoid double-counting if "Total" is a key
            total += value
    
    # Check if a total was already in the heuristics, otherwise use calculated
    total_val = heuristics.get("Total", total)
    
    # Filter out the pre-calculated total if it existed
    final_rows = [row for row in rows if not row.startswith("<tr><td>Total</td>")]
    final_rows.append(f"<tr class='total'><td><b>Total</b></td><td><b>{total_val:.2f}</b></td></tr>")
    
    return "".join(final_rows)


def node_to_html(node, node_id_counter=[0]):
    """Convert node to HTML list item recursively"""
    node_id_counter[0] += 1
    
    # Determine node styling
    classes = ["node"]
    if node.get('is_best_child', False):
        classes.append("best-path")
    if node.get('was_pruned', False):
        classes.append("pruned")
    if node.get('is_root', False):
        classes.append("root")
    
    # Node color based on eval score
    eval_score = node['eval_score']
    if eval_score > 5000:
        classes.append("score-high")
    elif eval_score > 0:
        classes.append("score-mid-high")
    elif eval_score > -5000:
        classes.append("score-mid-low")
    else:
        classes.append("score-low")
    
    # Build node label
    label_parts = []
    
    if not node.get('is_root', False):
        label_parts.append(f"<b>{format_move(node['move'])}</b>")
    else:
        label_parts.append("<b>ROOT</b>")
    
    label_parts.append(f"Eval: {eval_score:.2f}")
    label_parts.append(f"α={node['alpha']:.1f}, β={node['beta']:.1f}")
    label_parts.append(f"Depth: {node['depth']}")
    label_parts.append("MAX" if node['is_maximizing'] else "MIN")
    
    label = " | ".join(label_parts)
    
    # Build heuristics table
    heuristics_html = f"""
    <table class='heuristics'>
        <tr><th>Heuristic</th><th>Value</th></tr>
        {format_heuristics(node['heuristics'])}
    </table>
    """
    
    # Build legal moves list
    legal_moves_html = ""
    if 'legal_moves' in node and node['legal_moves']:
        moves_list_items = []
        
        # Get explored moves
        explored_move_strings = {format_move(child['move']) for child in node['children']}
        
        # Sort moves by static evaluation (descending for MAX, ascending for MIN)
        sorted_moves = sorted(
            node['legal_moves'],
            key=lambda m: m.get('static_eval', 0),
            reverse=node['is_maximizing']
        )
        
        for move in sorted_moves:
            move_str = format_move(move)
            static_eval = move.get('static_eval', 0)
            
            # Color code by evaluation
            eval_class = ""
            if static_eval > 5000:
                eval_class = "eval-high"
            elif static_eval > 0:
                eval_class = "eval-mid-high"
            elif static_eval > -5000:
                eval_class = "eval-mid-low"
            else:
                eval_class = "eval-low"
            
            if move_str in explored_move_strings:
                moves_list_items.append(
                    f"<li class='explored {eval_class}'>"
                    f"<b>{move_str}</b> "
                    f"<span class='eval-score'>({static_eval:.2f})</span>"
                    f" <span class='explored-tag'>[Explored]</span>"
                    f"</li>"
                )
            else:
                moves_list_items.append(
                    f"<li class='{eval_class}'>"
                    f"{move_str} "
                    f"<span class='eval-score'>({static_eval:.2f})</span>"
                    f"</li>"
                )
        
        legal_moves_html = f"""
        <h4 class='details-heading'>Legal Moves ({len(node['legal_moves'])}) - Sorted by Evaluation</h4>
        <ul class='legal-moves-list'>
            {''.join(moves_list_items)}
        </ul>
        """

    # Build HTML
    html = f"""
    <li class='{" ".join(classes)}'>
        <span class='node-label' onclick='toggleNode(this)'>{label}</span>
        <div class='node-details'>
            <h4 class='details-heading'>Heuristics</h4>
            {heuristics_html}
            {legal_moves_html}
        </div>
    """
    
    # Add children
    if node['children']:
        html += "<ul class='children'>"
        # Sort children: best-path first, then by score
        sorted_children = sorted(
            node['children'], 
            key=lambda x: (not x.get('is_best_child', False), -x['eval_score'] if node['is_maximizing'] else x['eval_score'])
        )
        for child in sorted_children:
            html += node_to_html(child, node_id_counter)
        html += "</ul>"
    
    html += "</li>"
    return html

def generate_html(json_data):
    """Generate complete HTML visualization"""
    
    html_template = """
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>Minimax Tree - Move {move_number}</title>
    <style>
        * {{
            margin: 0;
            padding: 0;
            box-sizing: border-box;
        }}
        
        body {{
            font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, Oxygen, Ubuntu, Cantarell, 'Open Sans', 'Helvetica Neue', sans-serif;
            background: #1e1e1e;
            color: #d4d4d4;
            padding: 20px;
        }}
        
        h1 {{
            color: #4fc3f7;
            margin-bottom: 10px;
        }}
        
        .info {{
            background: #2d2d30;
            padding: 15px;
            border-radius: 5px;
            margin-bottom: 20px;
        }}
        
        .board {{
            background: #1e1e1e;
            padding: 10px;
            border-radius: 5px;
            font-family: 'Courier New', monospace;
            font-size: 12px;
            white-space: pre;
            overflow-x: auto;
            margin-top: 10px;
            border: 1px solid #3c3c3c;
        }}
        
        .legend {{
            background: #252526;
            padding: 10px;
            border-radius: 5px;
            margin-top: 10px;
            font-size: 11px;
        }}
        
        .legend-item {{
            display: inline-block;
            margin-right: 15px;
        }}
        
        .tree-container {{
            background: #252526;
            padding: 20px;
            border-radius: 5px;
            overflow-x: auto;
        }}
        
        ul {{
            list-style-type: none;
            padding-left: 30px;
        }}
        
        li {{
            margin: 5px 0;
            position: relative;
        }}
        
        /* Tree connector lines */
        li::before, li::after {{
            content: '';
            position: absolute;
            left: -15px;
            background: #666;
        }}

        li::before {{
            top: 14px;
            width: 10px;
            height: 1px;
        }}
        
        li:not(:last-child)::after {{
            top: 14px;
            width: 1px;
            height: 100%;
        }}

        .node-label {{
            display: inline-block;
            padding: 8px 12px;
            border-radius: 4px;
            cursor: pointer;
            background: #3c3c3c;
            border-left: 4px solid #666;
            transition: all 0.2s;
            font-size: 13px;
        }}
        
        .node-label:hover {{
            background: #4c4c4c;
            transform: translateX(2px);
        }}
        
        .node.best-path > .node-label {{
            border-left-color: #4caf50;
            background: #2e5c2e;
            color: #e8f5e9;
        }}
        
        .node.pruned > .node-label {{
            border-left-color: #ff5252;
            background: #5c2e2e;
            opacity: 0.7;
        }}
        
        .node.root > .node-label {{
            border-left-color: #ffeb3b;
            background: #5c5c2e;
            font-size: 1.1em;
            color: #fffde7;
        }}
        
        /* Node coloring by score */
        .score-high > .node-label:not(.best-path):not(.root) {{ background: #2e5c2e; }}
        .score-mid-high > .node-label:not(.best-path):not(.root) {{ background: #3a4a3a; }}
        .score-mid-low > .node-label:not(.best-path):not(.root):not(.pruned) {{ background: #4a3a3a; }}
        .score-low > .node-label:not(.best-path):not(.root):not(.pruned) {{ background: #5c2e2e; }}

        
        .node-details {{
            display: none;
            margin: 10px 0 10px 20px;
            padding: 15px;
            background: #2d2d30;
            border-radius: 4px;
            border-left: 2px solid #4fc3f7;
            max-width: 600px;
        }}
        
        .node-details.show {{
            display: block;
        }}
        
        .details-heading {{
            color: #4fc3f7;
            font-size: 14px;
            margin-bottom: 8px;
            border-bottom: 1px solid #444;
            padding-bottom: 4px;
        }}
        
        .heuristics {{
            width: 100%;
            border-collapse: collapse;
            font-size: 13px;
        }}
        
        .heuristics th {{
            background: #3c3c3c;
            padding: 6px 8px;
            text-align: left;
            color: #4fc3f7;
        }}
        
        .heuristics td {{
            padding: 4px 8px;
            border-bottom: 1px solid #3c3c3c;
        }}
        
        .heuristics tr.total {{
            border-top: 2px solid #4fc3f7;
            font-weight: bold;
        }}
        
        .legal-moves-list {{
            list-style-type: disc;
            margin: 10px 0 10px 20px;
            font-size: 13px;
            padding-left: 20px; /* Re-enable padding for this list */
        }}
        
        .legal-moves-list li {{
            margin: 4px 0;
            padding-left: 0;
            color: #aaa;
        }}
        
        /* Disable tree lines for this sub-list */
        .legal-moves-list li::before,
        .legal-moves-list li::after {{
            display: none;
        }}
        
        .legal-moves-list li.explored {{
            color: #81c784; /* A lighter green */
            font-weight: 500;
        }}

        /* ==================== ADD THESE CSS RULES HERE ==================== */
        .eval-score {{
            color: #64b5f6;
            font-weight: bold;
            font-family: 'Courier New', monospace;
            margin-left: 5px;
        }}

        .explored-tag {{
            color: #81c784;
            font-size: 0.9em;
            margin-left: 5px;
        }}

        .legal-moves-list li.eval-high {{
            color: #81c784;
        }}

        .legal-moves-list li.eval-mid-high {{
            color: #aed581;
        }}

        .legal-moves-list li.eval-mid-low {{
            color: #ef9a9a;
        }}

        .legal-moves-list li.eval-low {{
            color: #e57373;
        }}

        .legal-moves-list li.explored {{
            font-weight: 600;
        }}
        /* ================================================================== */
        
        .children {{
            margin-left: 20px;
        }}
        
        .controls {{
            margin: 20px 0;
            padding: 15px;
            background: #2d2d30;
            border-radius: 5px;
        }}
        
        button {{
            background: #4fc3f7;
            color: #1e1e1e;
            border: none;
            padding: 10px 20px;
            border-radius: 4px;
            cursor: pointer;
            font-size: 14px;
            font-weight: 500;
            margin-right: 10px;
            transition: background 0.2s;
        }}
        
        button:hover {{
            background: #81d4fa;
        }}
    </style>
</head>
<body>
    <h1>Minimax Tree Visualization - Move #{move_number}</h1>
    
    <div class="info">
        <h3>Board State (at Root):</h3>
        <div class="board">{board_state}</div>
        
        <div class="legend">
            <div class="legend-item">🟢 <b>Green</b> = Best Path</div>
            <div class="legend-item">🔴 <b>Red</b> = Pruned</div>
            <div class="legend-item">🟡 <b>Yellow</b> = Root</div>
        </div>
    </div>
    
    <div class="controls">
        <button onclick="expandAll()">Expand All</button>
        <button onclick="collapseAll()">Collapse All</button>
        <button onclick="showBestPath()">Show Best Path Only</button>
    </div>
    
    <div class="tree-container">
        <ul id="tree">
            {tree_html}
        </ul>
    </div>
    
    <script>
        function toggleNode(element) {{
            const details = element.nextElementSibling;
            const children = element.parentElement.querySelector(':scope > .children');
            
            if (details) {{
                details.classList.toggle('show');
            }}
            // Only toggle children if they exist
            if (children) {{
                 children.style.display = children.style.display === 'none' ? 'block' : 'none';
            }}
        }}
        
        function setAllDetails(show) {{
             document.querySelectorAll('.node-details').forEach(el => {{
                if (show) {{
                    el.classList.add('show');
                }} else {{
                    el.classList.remove('show');
                }}
            }});
        }}
        
        function setAllChildren(display) {{
            document.querySelectorAll('#tree .children').forEach(el => el.style.display = display);
        }}

        function expandAll() {{
            setAllDetails(true);
            setAllChildren('block');
        }}
        
        function collapseAll() {{
            setAllDetails(false);
            setAllChildren('none');
            // Re-open the root's children
            const rootChildren = document.querySelector('#tree > li > .children');
            if(rootChildren) rootChildren.style.display = 'block';
        }}
        
        function showBestPath() {{
            collapseAll();
            document.querySelectorAll('.best-path').forEach(node => {{
                // Show details for best-path nodes
                const details = node.querySelector(':scope > .node-details');
                if (details) details.classList.add('show');
                
                // Show children of best-path nodes
                const children = node.querySelector(':scope > .children');
                if (children) children.style.display = 'block';
            }});
        }}
        
        // On page load, show the best path
        document.addEventListener('DOMContentLoaded', showBestPath);
    </script>
</body>
</html>
    """
    
    tree_html = node_to_html(json_data['tree'])
    
    return html_template.format(
        move_number=json_data['move_number'],
        board_state=json_data['root_board'].replace(" ", "&nbsp;"),
        tree_html=tree_html
    )

def main():
    if len(sys.argv) != 2:
        print("Usage: python visualize_tree.py <path_to_json_file>")
        sys.exit(1)
    
    json_file = Path(sys.argv[1])
    
    if not json_file.exists():
        print(f"Error: File not found: {json_file}")
        sys.exit(1)
    
    print(f"Loading {json_file}...")
    try:
        with open(json_file, 'r', encoding='utf-8') as f:
            data = json.load(f)
    except json.JSONDecodeError as e:
        print(f"Error: Failed to parse JSON file: {e}")
        sys.exit(1)
    except Exception as e:
        print(f"An error occurred: {e}")
        sys.exit(1)

    print("Generating HTML...")
    html = generate_html(data)
    
    output_file = json_file.with_suffix('.html')
    try:
        with open(output_file, 'w', encoding='utf-8') as f:
            f.write(html)
    except Exception as e:
        print(f"Error writing HTML file: {e}")
        sys.exit(1)
    
    print(f"✓ Visualization saved to: {output_file.resolve()}")
    
    # ================== ADD THIS BLOCK ==================
    try:
        # Convert the Path object to a 'file://' URL
        url = output_file.resolve().as_uri()
        print(f"Opening {url} in your default browser...")
        webbrowser.open(url)
    except Exception as e:
        print(f"Could not automatically open browser: {e}")
        print(f"Please open this file manually: {output_file.resolve()}")
    # ==================================================

if __name__ == "__main__":
    main()